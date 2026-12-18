//! Script the [kst](https://kst-plot.kde.org/) plotting program from Rust.
//!
//! kstrs speaks kst's scripting protocol (`devel-docs/ipc_protocol.md` in the kst
//! sources) over a local socket. This first version is a blocking client with
//! generic object calls: objects are named by handles (kst's short names, e.g.
//! `"V3"`), and their properties are JSON values as listed by
//! [`Client::describe`].
//!
//! ```no_run
//! use kstrs::{Client, json};
//!
//! let mut k = Client::connect()?;          // the running kst session
//! let ds = k.create("data_source", json!({"file": kstrs::path("data.dat")}))?;
//! let x = k.create("data_vector", json!({"data_source": ds, "field": "Column 1"}))?;
//! let y = k.create("data_vector", json!({"data_source": ds, "field": "Column 2"}))?;
//! let c = k.create("curve", json!({"x": x, "y": y, "color": "red"}))?;
//! let p = k.create("plot", json!({"title": "y against x"}))?;
//! k.call(&p, "add", json!({"object": c}))?;
//! k.set(&p, json!({"y_log": true}))?;
//! # Ok::<(), kstrs::Error>(())
//! ```
//!
//! Numbers travel as binary attachments ([`Array`]): editable vectors and
//! matrices take `&[T]` for any [`Element`] type, and [`Client::values`] reads
//! any vector's or matrix's values. [`Client::export`] renders tabs or a plot
//! to a file or to bytes.

mod array;
mod error;
mod interaction;
mod session;
mod stream;

use std::collections::VecDeque;
use std::io::{ErrorKind as IoErrorKind, Read, Write};
use std::os::unix::net::UnixStream;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

pub use serde_json::{json, Map, Value};

pub use array::{Array, Attachments, Element, Reply};
pub use error::{CloseReason, Error, ErrorKind, KstError, Result};
pub use interaction::{
    set_client_name, ActionEvent, ActionOptions, ClickEvent, CurveData, Icon, ImageHit, RangeEvent, ViewEvent,
    Where, MAX_ICON_BYTES,
};
pub use session::{kst_version, runtime_directory, sessions, SessionInfo, StartOptions};
pub use stream::{Dtype, Push, Stream, StreamBuilder};

/// Protocol versions this client speaks, best first.
pub const PROTOCOL_VERSIONS: &[&str] = &["1.0"];

const FIRST_PING_AFTER: Duration = Duration::from_secs(2);
const PING_INTERVAL: Duration = Duration::from_secs(3);
const PING_TIMEOUT: Duration = Duration::from_secs(10);
const MAX_FRAME: u32 = 1 << 30;

/// A message kst sent without being asked (e.g. `session.closing`).
#[derive(Debug, Clone, PartialEq)]
pub struct Event {
    pub method: String,
    pub params: Value,
}

/// What a notification says should be looked at again (protocol section 10.1).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum NotificationKind {
    /// An update cycle changed something: new data, objects edited, created or deleted.
    Data,
    /// The view changed: zoom, autoscale, layout, tabs, window size.
    Ui,
}

/// kst says looking again is worthwhile. It carries no values: read what you
/// need. Notifications that arrive while the program is busy are merged, so
/// their number means nothing.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Notification {
    pub kind: NotificationKind,
    /// The session generation; it grows when every handle became invalid (New
    /// Session, a .kst file opened, [`Client::clear`]).
    pub generation: i64,
    /// The generation changed since the previous notification: handles are gone.
    pub reset: bool,
    /// kst's update serial, for [`NotificationKind::Data`].
    pub serial: Option<i64>,
}

/// How [`Client::create_with`] creates an object (protocol section 10.4).
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct CreateOptions {
    /// Owned by this connection: kst deletes it when the connection closes and never
    /// saves it, unless something permanent comes to use it.
    pub temporary: bool,
    /// If an object of this type already has `props.name`, set the props on it instead.
    pub replace: bool,
}

/// What [`Client::read_frames`] returns: the samples of frames `from_frame..to_frame`.
#[derive(Debug, Clone, PartialEq)]
pub struct Frames {
    /// Where the samples start; later than asked if the vector no longer holds those frames.
    pub from_frame: i64,
    /// One past the last frame; pass it as the next `from_frame`.
    pub to_frame: i64,
    pub values: Vec<f64>,
}

/// An object as [`Client::list`] reports it.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ObjectInfo {
    pub handle: String,
    pub type_name: String,
    pub name: String,
}

/// A connection to one kst session.
pub struct Client {
    stream: UnixStream,
    socket: PathBuf,
    next_id: u64,
    buffer: Vec<u8>,
    events: VecDeque<Event>,
    view_events: VecDeque<ViewEvent>,
    closing: Option<CloseReason>,
    closed: bool,
    hello: Value,
    started: Option<session::Started>,
    generation: Option<i64>,
    /// How the client found kst, for [`Client::reconnect`].
    how: How,
    /// What this client asked `session.watch` for, restored by [`Client::reconnect`].
    watched: Map<String, Value>,
    /// This client's actions (id, `action.add` params without the icon, icon), restored by
    /// [`Client::reconnect`].
    actions: Vec<(String, Value, Option<Icon>)>,
}

/// How a client found its kst: where [`Client::reconnect`] looks again.
#[derive(Debug, Clone)]
pub(crate) enum How {
    Path(PathBuf),
    Default,
    Named(String),
    File(PathBuf),
    Start(StartOptions),
}

/// The Range menu (`session.data_range`): [`Client::data_range`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DataRange {
    /// Back by `scale` of the range shown.
    Back,
    /// Forward by `scale` of the range shown.
    Forward,
    /// Count from the end.
    ReadFromEnd,
    /// Read to the end.
    ReadToEnd,
    /// Reload the data from the sources.
    Reload,
}

impl DataRange {
    fn as_str(self) -> &'static str {
        match self {
            DataRange::Back => "back",
            DataRange::Forward => "forward",
            DataRange::ReadFromEnd => "read_from_end",
            DataRange::ReadToEnd => "read_to_end",
            DataRange::Reload => "reload",
        }
    }
}

impl Client {
    /// Connects to the running kst session: `$KST_SESSION` if set, else the only
    /// session running. With several, the error lists them.
    pub fn connect() -> Result<Client> {
        let socket = session::resolve(None)?;
        let mut client = Client::connect_path(socket)?;
        client.how = How::Default;
        Ok(client)
    }

    /// Connects to the session with this name.
    pub fn connect_named(name: &str) -> Result<Client> {
        let socket = session::resolve(Some(name))?;
        let mut client = Client::connect_path(socket)?;
        client.how = How::Named(name.to_string());
        Ok(client)
    }

    /// Connects to a running session, or starts a kst if there is none.
    ///
    /// `name` picks the session as [`Client::connect_named`] does (`None`: as
    /// [`Client::connect`] does). If nothing is running, kst is started with
    /// `options` (by default a window that outlives the program), under
    /// `name` unless `options.name` is set, so the next call connects to it
    /// instead of starting another.
    pub fn connect_or_start(name: Option<&str>, mut options: StartOptions) -> Result<Client> {
        let found = match name {
            Some(n) => Client::connect_named(n),
            None => Client::connect(),
        };
        match found {
            Err(Error::NotRunning(_)) => {
                if options.name.is_none() {
                    options.name = name.filter(|n| !n.contains('/')).map(String::from);
                }
                Client::start(options)
            }
            other => other,
        }
    }

    /// Connects to the session that has this .kst file open (relative to the current
    /// directory). With none, or several, the error says so.
    pub fn connect_file(file: impl AsRef<Path>) -> Result<Client> {
        let file = file.as_ref();
        let socket = session::resolve_file(file)?;
        let mut client = Client::connect_path(socket)?;
        let file = match std::env::current_dir() {
            Ok(d) if file.is_relative() => d.join(file),
            _ => file.to_path_buf(),
        };
        client.how = How::File(file);
        Ok(client)
    }

    /// Connects to the session listening on this socket.
    pub fn connect_path(socket: impl AsRef<Path>) -> Result<Client> {
        let socket = socket.as_ref().to_path_buf();
        let socket_for_how = socket.clone();
        let stream = UnixStream::connect(&socket).map_err(|e| {
            Error::NotRunning(format!("no kst session at {}: {}", socket.display(), e))
        })?;
        let mut client = Client {
            stream,
            socket,
            next_id: 0,
            buffer: Vec::new(),
            events: VecDeque::new(),
            view_events: VecDeque::new(),
            closing: None,
            closed: false,
            hello: Value::Null,
            started: None,
            generation: None,
            how: How::Path(socket_for_how),
            watched: Map::new(),
            actions: Vec::new(),
        };
        client.hello = client.request(
            "hello",
            json!({"protocol_versions": PROTOCOL_VERSIONS,
                   "client": {"name": interaction::client_name(), "version": env!("CARGO_PKG_VERSION"),
                              "language": "rust"}}),
        )?;
        Ok(client)
    }

    /// Starts a kst and connects to it. By default kst opens a window and
    /// outlives the client (see [`StartOptions`]); batch jobs use
    /// `headless: true, keep: false`, which makes the session private and
    /// owned by this client, so kst exits when the client is dropped.
    pub fn start(options: StartOptions) -> Result<Client> {
        let how = How::Start(options.clone());
        let mut client = session::start(options)?;
        client.how = how;
        Ok(client)
    }

    /// Connects again after kst went away (it crashed or was quit and restarted), waiting
    /// up to `timeout` for it to be back. The session is looked for as it was found the
    /// first time (the same name, file, socket, ...). With `restart`, a kst this client
    /// started ([`Client::start`]) that has exited is started again with the same options;
    /// for any other client `restart` is an [`Error::InvalidArgument`].
    ///
    /// What the client asked of kst comes back: its name, what it watches
    /// ([`Client::watch`], [`Client::watch_view`]) and its actions. Handles from before
    /// belong to the old session (the generation changed); events not yet taken are
    /// dropped. Open [`Stream`]s must be opened again: [`Stream::reopen`]. Calling it while
    /// connected replaces the connection.
    pub fn reconnect(&mut self, timeout: Duration, restart: bool) -> Result<()> {
        let options = match (&self.how, restart) {
            (How::Start(o), true) => Some(o.clone()),
            (_, true) => {
                return Err(Error::InvalidArgument(
                    "restart: kst is started again only by the client that started it".into(),
                ))
            }
            _ => None,
        };
        let _ = self.stream.shutdown(std::net::Shutdown::Both);
        self.closed = true;
        let deadline = Instant::now() + timeout;
        let mut fresh = loop {
            if let Some(o) = &options {
                if self.started.as_mut().map_or(true, |s| s.exited()) {
                    if let Some(s) = self.started.take() {
                        s.finish();
                    }
                    break Client::start(o.clone())?;
                }
            }
            match self.find_socket().and_then(Client::connect_path) {
                Ok(c) => break c,
                Err(Error::NotRunning(_)) | Err(Error::ConnectionClosed { .. }) => {}
                Err(e) => return Err(e),
            }
            if Instant::now() >= deadline {
                return Err(Error::NotRunning(format!("kst was not back within {:?}", timeout)));
            }
            std::thread::sleep(Duration::from_millis(200));
        };
        let how = std::mem::replace(&mut self.how, How::Default);
        let watched = std::mem::take(&mut self.watched);
        let actions = std::mem::take(&mut self.actions);
        let started = self.started.take();
        std::mem::swap(self, &mut fresh);
        // `fresh` is now the old connection; it goes, without the kst it may have started.
        drop(fresh);
        self.how = how;
        if self.started.is_none() {
            self.started = started;
        } else if let Some(s) = started {
            s.finish();
        }
        if !watched.is_empty() {
            let r = self.request("session.watch", Value::Object(watched.clone()))?;
            self.generation = r["generation"].as_i64();
            self.watched = watched;
        }
        for (id, params, icon) in actions {
            let mut att = Attachments::new();
            let mut p = params.clone();
            if icon.is_some() {
                p["icon"] = interaction::icon_value(&icon, &mut att)?;
            }
            self.request_attached("action.add", p, att)?;
            self.actions.push((id, params, icon));
        }
        Ok(())
    }

    fn find_socket(&self) -> Result<PathBuf> {
        match &self.how {
            How::Path(p) => Ok(p.clone()),
            How::Default => session::resolve(None),
            How::Named(n) => session::resolve(Some(n)),
            How::File(f) => session::resolve_file(f),
            How::Start(o) => match (&o.name, o.keep) {
                (Some(n), true) => session::resolve(Some(n)),
                _ => Ok(self.socket.clone()),
            },
        }
    }

    /// Whether the connection to kst is still there, as far as this client knows (it
    /// learns that it is gone when it next reads or writes).
    pub fn connected(&self) -> bool {
        !self.closed
    }

    /// What kst said in the handshake.
    pub fn hello(&self) -> &Value {
        &self.hello
    }

    pub fn protocol_version(&self) -> &str {
        self.hello["protocol_version"].as_str().unwrap_or("")
    }

    pub fn kst_version(&self) -> &str {
        self.hello["kst_version"].as_str().unwrap_or("")
    }

    pub fn socket(&self) -> &Path {
        &self.socket
    }

    /// The events received so far (taken out of the queue).
    pub fn take_events(&mut self) -> Vec<Event> {
        self.events.drain(..).collect()
    }

    // ---- requests ------------------------------------------------------------

    /// Sends any request and returns its result.
    pub fn request(&mut self, method: &str, params: Value) -> Result<Value> {
        self.request_with_timeout(method, params, None)
    }

    /// Like [`Client::request`], giving up (and cancelling the request if it has not
    /// started) after `timeout`.
    pub fn request_with_timeout(&mut self, method: &str, params: Value, timeout: Option<Duration>) -> Result<Value> {
        self.exchange(method, params, &[], timeout).map(|r| r.result)
    }

    /// Sends a request with arrays attached (their references are in `params`, see
    /// [`Attachments`]); returns the result with the reply's arrays.
    pub fn request_attached(&mut self, method: &str, params: Value, attachments: Attachments) -> Result<Reply> {
        self.exchange(method, params, &attachments.arrays, None)
    }

    fn exchange(&mut self, method: &str, params: Value, arrays: &[Array], timeout: Option<Duration>) -> Result<Reply> {
        let id = self.new_id();
        let mut message = json!({"jsonrpc": "2.0", "id": id, "method": method});
        if params.as_object().is_some_and(|o| !o.is_empty()) {
            message["params"] = params;
        }
        self.send_with(&message, arrays)?;
        let (response, blobs) = self.wait_for(&[json!(id)], timeout)?;
        if let Some(error) = response.get("error") {
            return Err(Error::Kst(KstError::from_json(error)));
        }
        Ok(Reply::new(response.get("result").cloned().unwrap_or(Value::Null), blobs))
    }

    /// Sends a request without id: kst does not answer it.
    pub fn notify(&mut self, method: &str, params: Value) -> Result<()> {
        self.send(&json!({"jsonrpc": "2.0", "method": method, "params": params}))
    }

    /// Starts a batch: requests that run together, in one round trip (see [`Batch`]).
    pub fn batch(&mut self) -> Batch {
        Batch { prefix: format!("b{}.", self.new_id()), requests: Vec::new(), attachments: Attachments::new() }
    }

    /// Sends a batch; returns one result per request, in order.
    pub fn send_batch(&mut self, batch: Batch) -> Result<Vec<std::result::Result<Value, KstError>>> {
        if batch.requests.is_empty() {
            return Ok(Vec::new());
        }
        let ids: Vec<Value> = batch.requests.iter().map(|r| r["id"].clone()).collect();
        self.send_with(&Value::Array(batch.requests), &batch.attachments.arrays)?;
        let (response, _) = self.wait_for(&ids, None)?;
        let responses = match response {
            Value::Array(a) => a,
            other => {
                return Err(Error::Kst(KstError::from_json(other.get("error").unwrap_or(&Value::Null))));
            }
        };
        Ok(ids
            .iter()
            .map(|id| {
                let r = responses.iter().find(|r| &r["id"] == id);
                match r {
                    Some(r) if r.get("error").is_some() => Err(KstError::from_json(&r["error"])),
                    Some(r) => Ok(r.get("result").cloned().unwrap_or(Value::Null)),
                    None => Err(KstError {
                        kind: ErrorKind::Internal,
                        code: -32603,
                        message: "no response".into(),
                        data: Map::new(),
                    }),
                }
            })
            .collect())
    }

    // ---- objects -------------------------------------------------------------

    /// kst's type registry and method list.
    pub fn describe(&mut self) -> Result<Value> {
        self.request("describe", json!({}))
    }

    /// Creates an object; returns its handle.
    pub fn create(&mut self, type_name: &str, props: Value) -> Result<String> {
        let r = self.request("object.create", json!({"type": type_name, "props": props}))?;
        Ok(r["handle"].as_str().unwrap_or("").to_string())
    }

    /// Creates an object, temporary or replacing an existing one of that name
    /// ([`CreateOptions`]); returns its handle and whether it replaced one.
    pub fn create_with(&mut self, type_name: &str, props: Value, options: CreateOptions) -> Result<(String, bool)> {
        let mut params = json!({"type": type_name, "props": props});
        if options.temporary {
            params["temporary"] = json!(true);
        }
        if options.replace {
            params["replace"] = json!(true);
        }
        let r = self.request("object.create", params)?;
        Ok((r["handle"].as_str().unwrap_or("").to_string(), r["replaced"].as_bool().unwrap_or(false)))
    }

    /// Reads properties (all readable ones if `props` is empty).
    pub fn get(&mut self, handle: &str, props: &[&str]) -> Result<Map<String, Value>> {
        let mut params = json!({"handle": handle});
        if !props.is_empty() {
            params["props"] = json!(props);
        }
        let r = self.request("object.get", params)?;
        Ok(r["props"].as_object().cloned().unwrap_or_default())
    }

    /// Reads one property.
    pub fn get_prop(&mut self, handle: &str, prop: &str) -> Result<Value> {
        Ok(self.get(handle, &[prop])?.remove(prop).unwrap_or(Value::Null))
    }

    /// The kst type of an object.
    pub fn type_of(&mut self, handle: &str) -> Result<String> {
        let r = self.request("object.get", json!({"handle": handle, "props": ["type"]}))?;
        Ok(r["type"].as_str().unwrap_or("").to_string())
    }

    /// Sets properties; all are checked before any is changed.
    pub fn set(&mut self, handle: &str, props: Value) -> Result<()> {
        self.request("object.set", json!({"handle": handle, "props": props})).map(|_| ())
    }

    /// Calls an object's method; returns its value, if it has one.
    pub fn call(&mut self, handle: &str, method: &str, args: Value) -> Result<Option<Value>> {
        let r = self.request("object.call", json!({"handle": handle, "method": method, "args": args}))?;
        Ok(r.get("value").cloned())
    }

    /// Lists objects, optionally only of a type (and its subtypes) or with a descriptive name.
    pub fn list(&mut self, type_name: Option<&str>, name: Option<&str>) -> Result<Vec<ObjectInfo>> {
        let mut params = Map::new();
        if let Some(t) = type_name {
            params.insert("type".into(), json!(t));
        }
        if let Some(n) = name {
            params.insert("name".into(), json!(n));
        }
        let r = self.request("object.list", Value::Object(params))?;
        Ok(r["objects"]
            .as_array()
            .map(|a| {
                a.iter()
                    .map(|o| ObjectInfo {
                        handle: o["handle"].as_str().unwrap_or("").into(),
                        type_name: o["type"].as_str().unwrap_or("").into(),
                        name: o["name"].as_str().unwrap_or("").into(),
                    })
                    .collect()
            })
            .unwrap_or_default())
    }

    /// Deletes an object (with `cascade`, also everything that uses it); returns the
    /// handles deleted.
    pub fn delete(&mut self, handle: &str, cascade: bool) -> Result<Vec<String>> {
        let r = self.request("object.delete", json!({"handle": handle, "cascade": cascade}))?;
        Ok(r["deleted"]
            .as_array()
            .map(|a| a.iter().filter_map(|v| v.as_str().map(String::from)).collect())
            .unwrap_or_default())
    }

    // ---- arrays (section 9) ---------------------------------------------------

    /// Creates an editable vector holding these values; returns its handle.
    pub fn editable_vector<T: Element>(&mut self, values: &[T]) -> Result<String> {
        self.create_with_values("editable_vector", Array::from_slice(values))
    }

    /// Creates an editable matrix of `height` rows of `width` values (row 0 at the
    /// bottom); returns its handle. Set `x_min`, `y_min`, `x_step` and `y_step` with
    /// [`Client::set`].
    pub fn editable_matrix<T: Element>(&mut self, values: &[T], height: usize, width: usize) -> Result<String> {
        self.create_with_values("editable_matrix", Array::from_rows(values, height, width)?)
    }

    /// Replaces an editable vector's values (its length may change).
    pub fn set_values<T: Element>(&mut self, handle: &str, values: &[T]) -> Result<()> {
        self.set_array(handle, Array::from_slice(values))
    }

    /// Replaces an editable matrix's values (its size may change).
    pub fn set_matrix_values<T: Element>(&mut self, handle: &str, values: &[T], height: usize, width: usize) -> Result<()> {
        self.set_array(handle, Array::from_rows(values, height, width)?)
    }

    /// A vector's values (shape `[length]`) or a matrix's (shape `[height, width]`,
    /// row 0 at the bottom), as kst holds them (f64). [`Array::to_f64`] gives the
    /// numbers.
    pub fn values(&mut self, handle: &str) -> Result<Array> {
        let reply = self.request_attached("object.get", json!({"handle": handle, "props": ["values"]}), Attachments::new())?;
        reply
            .array(&reply.result["props"]["values"])
            .ok_or_else(|| Error::Protocol("object.get: no array in the reply".into()))
    }

    fn create_with_values(&mut self, type_name: &str, values: Array) -> Result<String> {
        let mut att = Attachments::new();
        let v = att.add(values);
        let r = self.request_attached("object.create", json!({"type": type_name, "props": {"values": v}}), att)?;
        Ok(r.result["handle"].as_str().unwrap_or("").to_string())
    }

    fn set_array(&mut self, handle: &str, values: Array) -> Result<()> {
        let mut att = Attachments::new();
        let v = att.add(values);
        self.request_attached("object.set", json!({"handle": handle, "props": {"values": v}}), att).map(|_| ())
    }

    // ---- live updates (section 10) --------------------------------------------

    /// Turns notifications on or off ([`NotificationKind`]); returns the session generation.
    /// They are for efficiency only: polling on a timer gets the same answers.
    pub fn watch(&mut self, data: bool, ui: bool) -> Result<i64> {
        let r = self.request("session.watch", json!({"data": data, "ui": ui}))?;
        self.watched.insert("data".into(), json!(data));
        self.watched.insert("ui".into(), json!(ui));
        let generation = r["generation"].as_i64().unwrap_or(0);
        if self.generation.is_none() {
            self.generation = Some(generation);
        }
        Ok(generation)
    }

    /// The next notification, waiting up to `timeout` (`None`: as long as it takes);
    /// `Ok(None)` on timeout.
    pub fn next_notification(&mut self, timeout: Option<Duration>) -> Result<Option<Notification>> {
        let deadline = timeout.map(|t| Instant::now() + t);
        loop {
            if let Some(n) = self.take_notification() {
                return Ok(Some(n));
            }
            if deadline.is_some_and(|d| Instant::now() >= d) {
                return Ok(None);
            }
            // Wake now and then to see what read_message queued.
            let wake = Instant::now() + Duration::from_millis(200);
            let until = deadline.map_or(wake, |d| d.min(wake));
            // A response here answers nothing: no request is waiting.
            let _ = self.read_message(Some(until))?;
        }
    }

    /// The notifications that have arrived, without waiting: at most one of each kind.
    /// Other events (actions, clicks, zooms) stay queued for [`Client::next_event`].
    pub fn poll_notifications(&mut self) -> Result<Vec<Notification>> {
        while self.read_message(Some(Instant::now()))?.is_some() {}
        let mut out = Vec::new();
        while let Some(n) = self.take_notification() {
            out.push(n);
        }
        Ok(out)
    }

    /// Merges the queued data/ui events into one notification of the first kind queued.
    fn take_notification(&mut self) -> Option<Notification> {
        let mut found: Option<Notification> = None;
        let mut kept = VecDeque::new();
        for e in self.events.drain(..) {
            let kind = match e.method.as_str() {
                "data.changed" => NotificationKind::Data,
                "ui.changed" => NotificationKind::Ui,
                _ => {
                    kept.push_back(e);
                    continue;
                }
            };
            let generation = e.params["generation"].as_i64().unwrap_or(0);
            let reset = self.generation.is_some_and(|g| g != generation);
            self.generation = Some(generation);
            let serial = e.params["serial"].as_i64();
            match &mut found {
                None => found = Some(Notification { kind, generation, reset, serial }),
                Some(f) if f.kind == kind => {
                    f.reset |= reset;
                    f.generation = generation;
                    f.serial = serial.or(f.serial);
                }
                Some(_) => kept.push_back(e),
            }
        }
        self.events = kept;
        found
    }

    /// A data vector's samples for frames `from_frame..` (all it holds if `None`); pass
    /// the returned `to_frame` as the next `from_frame` to get only new data.
    pub fn read_frames(&mut self, handle: &str, from_frame: Option<i64>) -> Result<Frames> {
        let args = match from_frame {
            Some(f) => json!({"from_frame": f}),
            None => json!({}),
        };
        let reply = self.request_attached(
            "object.call",
            json!({"handle": handle, "method": "read", "args": args}),
            Attachments::new(),
        )?;
        let value = &reply.result["value"];
        let values = reply
            .array(&value["values"])
            .ok_or_else(|| Error::Protocol("read: no array in the reply".into()))?
            .to_f64();
        Ok(Frames {
            from_frame: value["from_frame"].as_i64().unwrap_or(0),
            to_frame: value["to_frame"].as_i64().unwrap_or(0),
            values,
        })
    }

    /// Shows a message in kst's status bar: level `"info"`, `"warning"` (orange) or
    /// `"error"` (red); `timeout_ms` how long (`None`: 10 s; `Some(0)`: until the next).
    pub fn notify_user(&mut self, message: &str, level: &str, timeout_ms: Option<u32>) -> Result<()> {
        let mut params = json!({"message": message, "level": level});
        if let Some(t) = timeout_ms {
            params["timeout_ms"] = json!(t);
        }
        self.request("session.notify", params).map(|_| ())
    }

    // ---- export (section 5.12) ----------------------------------------------

    /// Renders tabs (or one view item) and returns the files' bytes: one per tab, or a
    /// single multi-page file for pdf.
    pub fn export(&mut self, options: &ExportOptions) -> Result<Vec<Vec<u8>>> {
        let reply = self.request_attached("session.export", options.params(None), Attachments::new())?;
        let data = reply.result["data"].as_array().cloned().unwrap_or_default();
        data.iter()
            .map(|r| {
                reply.array(r).map(Array::into_bytes).ok_or_else(|| Error::Protocol("session.export: no data".into()))
            })
            .collect()
    }

    /// Renders tabs (or one view item) to a file on kst's machine; returns the files
    /// written (one per tab, `<base>_<tab name>.<ext>`, unless the format is pdf).
    pub fn export_to_file(&mut self, file: impl AsRef<Path>, options: &ExportOptions) -> Result<Vec<String>> {
        let r = self.request("session.export", options.params(Some(file.as_ref())))?;
        Ok(r["files"]
            .as_array()
            .map(|a| a.iter().filter_map(|v| v.as_str().map(String::from)).collect())
            .unwrap_or_default())
    }

    // ---- session -------------------------------------------------------------

    /// Facts about the session: name, pid, file, cwd, times, clients, ...
    pub fn session_info(&mut self) -> Result<Value> {
        self.request("session.info", json!({}))
    }

    /// Moves every data vector and matrix as the Range menu does (`session.data_range`);
    /// `scale` (default 1) is the fraction of the range shown that `Back` and `Forward` move
    /// by.
    pub fn data_range(&mut self, action: DataRange, scale: Option<f64>) -> Result<()> {
        let mut params = json!({"action": action.as_str()});
        if let Some(s) = scale {
            params["scale"] = json!(s);
        }
        self.request("session.data_range", params)?;
        Ok(())
    }

    /// A label on the current tab with this text (kst's label syntax); place and style it
    /// with [`Client::set`] (`parent`, `pos`, `data_pos`, `font_size`, ...), or use
    /// [`Client::create`] to give everything at once.
    pub fn label(&mut self, text: &str) -> Result<String> {
        self.create("label", json!({"text": text}))
    }

    /// The legend of this plot: made if the plot has none, else the one it has.
    pub fn legend(&mut self, plot: &str) -> Result<String> {
        self.create("legend", json!({"plot": plot}))
    }

    /// A shared-axis box around these plots (all on one tab): they move into it and share
    /// their axes as their ranges suggest; [`Client::set`] `share_x`/`share_y` to choose.
    /// Deleting the box puts the plots back on the tab.
    pub fn shared_axis_box(&mut self, plots: &[&str]) -> Result<String> {
        self.create("shared_axis_box", json!({"plots": plots}))
    }

    /// Runs an update cycle now and returns when data sources have been read.
    pub fn wait_for_data(&mut self) -> Result<()> {
        self.request("session.wait_for_data", json!({})).map(|_| ())
    }

    /// Saves the session (to its current file if `file` is `None`); returns the file.
    pub fn save(&mut self, file: Option<&Path>) -> Result<String> {
        let params = match file {
            Some(f) => json!({"file": path(f)}),
            None => json!({}),
        };
        let r = self.request("session.save", params)?;
        Ok(r["file"].as_str().unwrap_or("").to_string())
    }

    /// Replaces the session with a .kst file, without asking to save the current one.
    pub fn open(&mut self, file: &Path) -> Result<()> {
        self.request("session.open", json!({"file": path(file)})).map(|_| ())
    }

    /// Clears the session, like File > New Session, without asking.
    pub fn clear(&mut self) -> Result<()> {
        self.request("session.clear", json!({})).map(|_| ())
    }

    /// The tabs: (index, name).
    pub fn tabs(&mut self) -> Result<Vec<(i64, String)>> {
        let r = self.request("session.tabs", json!({}))?;
        Ok(r["tabs"]
            .as_array()
            .map(|a| {
                a.iter()
                    .map(|t| (t["index"].as_i64().unwrap_or(0), t["name"].as_str().unwrap_or("").to_string()))
                    .collect()
            })
            .unwrap_or_default())
    }

    /// Quits kst without asking to save.
    pub fn quit(&mut self) -> Result<()> {
        match self.request("session.quit", json!({})) {
            Ok(_) | Err(Error::ConnectionClosed { .. }) => Ok(()),
            Err(e) => Err(e),
        }
    }

    // ---- wire ----------------------------------------------------------------

    fn new_id(&mut self) -> u64 {
        self.next_id += 1;
        self.next_id
    }

    fn closed_error(&self, in_flight: bool) -> Error {
        Error::ConnectionClosed {
            reason: self.closing.unwrap_or(CloseReason::Crash),
            outcome_unknown: in_flight,
        }
    }

    fn send(&mut self, message: &Value) -> Result<()> {
        self.send_with(message, &[])
    }

    fn send_with(&mut self, message: &Value, arrays: &[Array]) -> Result<()> {
        if self.closed {
            return Err(self.closed_error(false));
        }
        let json = serde_json::to_vec(message).map_err(|e| Error::Protocol(e.to_string()))?;
        let area = array::blob_area_size(arrays);
        let length = 4 + json.len() + area;
        if length > MAX_FRAME as usize {
            return Err(Error::InvalidArgument(format!("message too large for one frame ({} bytes)", length)));
        }
        let mut frame = Vec::with_capacity(4 + length);
        frame.extend_from_slice(&(length as u32).to_le_bytes());
        frame.extend_from_slice(&(json.len() as u32).to_le_bytes());
        frame.extend_from_slice(&json);
        array::encode_blobs(arrays, &mut frame);
        if self.stream.write_all(&frame).is_err() {
            // Take in what kst sent before it went away (session.closing says it quit).
            while let Ok(Some(_)) = self.read_message(Some(Instant::now() + Duration::from_millis(500))) {}
            self.closed = true;
            return Err(self.closed_error(false));
        }
        Ok(())
    }

    /// Reads one message and its blobs, handling events. `None` if `deadline` passed first.
    fn read_message(&mut self, deadline: Option<Instant>) -> Result<Option<(Value, Vec<Vec<u8>>)>> {
        // A deadline already past still reads what has arrived, once, without waiting:
        // poll_events and poll_notifications pass Instant::now().
        let mut polled = false;
        loop {
            if self.buffer.len() >= 8 {
                let length = u32::from_le_bytes(self.buffer[0..4].try_into().unwrap());
                let json_length = u32::from_le_bytes(self.buffer[4..8].try_into().unwrap());
                if !(4..=MAX_FRAME).contains(&length) || json_length > length - 4 {
                    self.closed = true;
                    return Err(Error::Protocol("bad frame from kst".into()));
                }
                let total = 4 + length as usize;
                if self.buffer.len() >= total {
                    let json_end = 8 + json_length as usize;
                    let message: Option<Value> = serde_json::from_slice(&self.buffer[8..json_end]).ok();
                    let blobs = array::decode_blobs(&self.buffer[json_end..total]);
                    self.buffer.drain(..total);
                    let (message, blobs) = match (message, blobs) {
                        (Some(m), Some(b)) => (m, b),
                        _ => continue,
                    };
                    if message.is_object() && message.get("id").is_none() {
                        let method = message["method"].as_str().unwrap_or("").to_string();
                        if method == "session.closing" {
                            self.closing = Some(CloseReason::Quit);
                        }
                        let params = message.get("params").cloned().unwrap_or(Value::Null);
                        self.events.push_back(Event { method, params });
                        continue;
                    }
                    return Ok(Some((message, blobs)));
                }
            }
            if self.closed {
                return Err(self.closed_error(true));
            }
            let wait = match deadline {
                Some(d) => {
                    let now = Instant::now();
                    if now >= d {
                        if polled {
                            return Ok(None);
                        }
                        polled = true;
                        self.stream.set_nonblocking(true).ok();
                        let mut chunk = [0u8; 65536];
                        let r = self.stream.read(&mut chunk);
                        self.stream.set_nonblocking(false).ok();
                        match r {
                            Ok(0) => self.closed = true,
                            Ok(n) => self.buffer.extend_from_slice(&chunk[..n]),
                            Err(e) if e.kind() == IoErrorKind::WouldBlock || e.kind() == IoErrorKind::Interrupted => {
                                return Ok(None);
                            }
                            Err(_) => self.closed = true,
                        }
                        continue;
                    }
                    Some((d - now).max(Duration::from_millis(1)))
                }
                None => None,
            };
            self.stream.set_read_timeout(wait).ok();
            let mut chunk = [0u8; 65536];
            match self.stream.read(&mut chunk) {
                Ok(0) => {
                    self.closed = true;
                }
                Ok(n) => self.buffer.extend_from_slice(&chunk[..n]),
                Err(e) if e.kind() == IoErrorKind::WouldBlock || e.kind() == IoErrorKind::TimedOut => {
                    return Ok(None);
                }
                Err(e) if e.kind() == IoErrorKind::Interrupted => {}
                Err(_) => {
                    self.closed = true;
                }
            }
        }
    }

    /// Waits for the response to the requests with these ids, pinging kst while it
    /// takes long (section 7 of the spec).
    fn wait_for(&mut self, ids: &[Value], timeout: Option<Duration>) -> Result<(Value, Vec<Vec<u8>>)> {
        let start = Instant::now();
        let deadline = timeout.map(|t| start + t);
        let mut next_ping = start + FIRST_PING_AFTER;
        let mut ping: Option<(u64, Instant)> = None;
        loop {
            let mut wake = match ping {
                Some((_, sent)) => sent + PING_TIMEOUT,
                None => next_ping,
            };
            if let Some(d) = deadline {
                wake = wake.min(d);
            }
            match self.read_message(Some(wake))? {
                Some((Value::Array(responses), blobs)) => {
                    if responses.iter().any(|r| ids.contains(&r["id"])) {
                        return Ok((Value::Array(responses), blobs));
                    }
                }
                Some((response, blobs)) => {
                    let id = &response["id"];
                    if id.is_null() || ids.contains(id) {
                        return Ok((response, blobs));
                    }
                    if let Some((ping_id, _)) = ping {
                        if id == &json!(ping_id) {
                            ping = None;
                            next_ping = Instant::now() + PING_INTERVAL;
                        }
                    }
                    // else: the answer to a request given up on; dropped
                }
                None => {
                    let now = Instant::now();
                    if deadline.is_some_and(|d| now >= d) {
                        let _ = self.notify("cancel", json!({"ids": ids}));
                        return Err(Error::Timeout);
                    }
                    match ping {
                        Some((_, sent)) if now - sent >= PING_TIMEOUT => return Err(Error::KstUnresponsive),
                        None if now >= next_ping => {
                            let id = self.new_id();
                            self.send(&json!({"jsonrpc": "2.0", "id": id, "method": "ping"}))?;
                            ping = Some((id, now));
                        }
                        _ => {}
                    }
                }
            }
        }
    }
}

impl Drop for Client {
    fn drop(&mut self) {
        let _ = self.stream.shutdown(std::net::Shutdown::Both);
        if let Some(started) = self.started.take() {
            started.finish();
        }
    }
}

/// Requests sent together with [`Client::send_batch`]: they run contiguously on
/// kst's GUI thread. A request can use the handle created by an earlier one with
/// [`BatchRef::handle`].
pub struct Batch {
    prefix: String,
    requests: Vec<Value>,
    attachments: Attachments,
}

/// A request in a batch.
#[derive(Debug, Clone, PartialEq)]
pub struct BatchRef {
    id: String,
    index: usize,
}

impl BatchRef {
    /// Stands for the handle this request creates (`{"$ref": id}`).
    pub fn handle(&self) -> Value {
        json!({"$ref": self.id})
    }

    /// The position of this request's result in what [`Client::send_batch`] returns.
    pub fn index(&self) -> usize {
        self.index
    }
}

impl Batch {
    /// Adds a request.
    pub fn request(&mut self, method: &str, params: Value) -> BatchRef {
        let index = self.requests.len();
        let id = format!("{}{}", self.prefix, index);
        self.requests.push(json!({"jsonrpc": "2.0", "id": id, "method": method, "params": params}));
        BatchRef { id, index }
    }

    /// Adds an `object.create`.
    pub fn create(&mut self, type_name: &str, props: Value) -> BatchRef {
        self.request("object.create", json!({"type": type_name, "props": props}))
    }

    /// Attaches an array to the batch; returns its reference, to put in a request's params.
    pub fn attach(&mut self, array: Array) -> Value {
        self.attachments.add(array)
    }

    pub fn len(&self) -> usize {
        self.requests.len()
    }

    pub fn is_empty(&self) -> bool {
        self.requests.is_empty()
    }
}

/// What [`Client::export`] and [`Client::export_to_file`] render, and how.
#[derive(Debug, Clone, Default)]
pub struct ExportOptions {
    /// `"png"`, `"jpg"`, `"svg"`, `"pdf"`, ... (`session_info()["export_formats"]`).
    /// Default: the file's suffix, else png.
    pub format: Option<String>,
    /// Tab indexes. Default: the current tab.
    pub tabs: Option<Vec<i64>>,
    /// A plot (or other view item) to export on its own, instead of tabs.
    pub item: Option<String>,
    /// Width and height: pixels, or points for pdf and svg; either may be 0 to keep
    /// the aspect ratio. Default: the size on screen (give it for headless kst).
    pub size: Option<(f64, f64)>,
}

impl ExportOptions {
    fn params(&self, file: Option<&Path>) -> Value {
        let mut p = Map::new();
        if let Some(f) = file {
            p.insert("file".into(), path(f));
        }
        if let Some(f) = &self.format {
            p.insert("format".into(), json!(f));
        }
        if let Some(t) = &self.tabs {
            p.insert("tabs".into(), json!(t));
        }
        if let Some(i) = &self.item {
            p.insert("item".into(), json!(i));
        }
        if let Some((w, h)) = self.size {
            p.insert("size".into(), json!([w, h]));
        }
        Value::Object(p)
    }
}

/// A path as kst wants it: absolute (relative paths are relative to this program,
/// not to kst). `IPC:<name>`, an IPC data source, is passed as it is.
pub fn path(p: impl AsRef<Path>) -> Value {
    let p = p.as_ref();
    if let Some(s) = p.to_str() {
        if s.starts_with("IPC:") {
            return json!(s);
        }
    }
    let abs = if p.is_absolute() {
        p.to_path_buf()
    } else {
        std::env::current_dir().map(|d| d.join(p)).unwrap_or_else(|_| p.to_path_buf())
    };
    json!(abs.to_string_lossy())
}

/// A float as the protocol sends it (NaN and infinities as strings).
pub fn float(value: f64) -> Value {
    if value.is_nan() {
        json!("nan")
    } else if value.is_infinite() {
        json!(if value > 0.0 { "inf" } else { "-inf" })
    } else {
        json!(value)
    }
}

/// Reads a float as the protocol sends it.
pub fn as_f64(value: &Value) -> Option<f64> {
    match value {
        Value::Number(n) => n.as_f64(),
        Value::String(s) => match s.as_str() {
            "nan" => Some(f64::NAN),
            "inf" => Some(f64::INFINITY),
            "-inf" => Some(f64::NEG_INFINITY),
            _ => None,
        },
        _ => None,
    }
}
