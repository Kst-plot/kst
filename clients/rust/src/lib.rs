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

mod error;
mod session;

use std::collections::VecDeque;
use std::io::{ErrorKind as IoErrorKind, Read, Write};
use std::os::unix::net::UnixStream;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

pub use serde_json::{json, Map, Value};

pub use error::{CloseReason, Error, ErrorKind, KstError, Result};
pub use session::{runtime_directory, sessions, SessionInfo, StartOptions};

/// Protocol versions this client speaks, best first.
pub const PROTOCOL_VERSIONS: &[&str] = &["0.1"];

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
    closing: Option<CloseReason>,
    closed: bool,
    hello: Value,
    started: Option<session::Started>,
}

impl Client {
    /// Connects to the running kst session: `$KST_SESSION` if set, else the only
    /// session running. With several, the error lists them.
    pub fn connect() -> Result<Client> {
        let socket = session::resolve(None)?;
        Client::connect_path(socket)
    }

    /// Connects to the session with this name.
    pub fn connect_named(name: &str) -> Result<Client> {
        let socket = session::resolve(Some(name))?;
        Client::connect_path(socket)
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

    /// Connects to the session listening on this socket.
    pub fn connect_path(socket: impl AsRef<Path>) -> Result<Client> {
        let socket = socket.as_ref().to_path_buf();
        let stream = UnixStream::connect(&socket).map_err(|e| {
            Error::NotRunning(format!("no kst session at {}: {}", socket.display(), e))
        })?;
        let mut client = Client {
            stream,
            socket,
            next_id: 0,
            buffer: Vec::new(),
            events: VecDeque::new(),
            closing: None,
            closed: false,
            hello: Value::Null,
            started: None,
        };
        client.hello = client.request(
            "hello",
            json!({"protocol_versions": PROTOCOL_VERSIONS, "client": "kstrs",
                   "client_version": env!("CARGO_PKG_VERSION")}),
        )?;
        Ok(client)
    }

    /// Starts a kst and connects to it. By default kst opens a window and
    /// outlives the client (see [`StartOptions`]); batch jobs use
    /// `headless: true, keep: false`, which makes the session private and
    /// owned by this client, so kst exits when the client is dropped.
    pub fn start(options: StartOptions) -> Result<Client> {
        session::start(options)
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
        let id = self.new_id();
        let mut message = json!({"jsonrpc": "2.0", "id": id, "method": method});
        if params.as_object().is_some_and(|o| !o.is_empty()) {
            message["params"] = params;
        }
        self.send(&message)?;
        let response = self.wait_for(&[json!(id)], timeout)?;
        if let Some(error) = response.get("error") {
            return Err(Error::Kst(KstError::from_json(error)));
        }
        Ok(response.get("result").cloned().unwrap_or(Value::Null))
    }

    /// Sends a request without id: kst does not answer it.
    pub fn notify(&mut self, method: &str, params: Value) -> Result<()> {
        self.send(&json!({"jsonrpc": "2.0", "method": method, "params": params}))
    }

    /// Starts a batch: requests that run together, in one round trip (see [`Batch`]).
    pub fn batch(&mut self) -> Batch {
        Batch { prefix: format!("b{}.", self.new_id()), requests: Vec::new() }
    }

    /// Sends a batch; returns one result per request, in order.
    pub fn send_batch(&mut self, batch: Batch) -> Result<Vec<std::result::Result<Value, KstError>>> {
        if batch.requests.is_empty() {
            return Ok(Vec::new());
        }
        let ids: Vec<Value> = batch.requests.iter().map(|r| r["id"].clone()).collect();
        self.send(&Value::Array(batch.requests))?;
        let response = self.wait_for(&ids, None)?;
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

    // ---- session -------------------------------------------------------------

    /// Facts about the session: name, pid, file, cwd, times, clients, ...
    pub fn session_info(&mut self) -> Result<Value> {
        self.request("session.info", json!({}))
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
        if self.closed {
            return Err(self.closed_error(false));
        }
        let json = serde_json::to_vec(message).map_err(|e| Error::Protocol(e.to_string()))?;
        let mut frame = Vec::with_capacity(json.len() + 8);
        frame.extend_from_slice(&(json.len() as u32 + 4).to_le_bytes());
        frame.extend_from_slice(&(json.len() as u32).to_le_bytes());
        frame.extend_from_slice(&json);
        if self.stream.write_all(&frame).is_err() {
            // Take in what kst sent before it went away (session.closing says it quit).
            while let Ok(Some(_)) = self.read_message(Some(Instant::now() + Duration::from_millis(500))) {}
            self.closed = true;
            return Err(self.closed_error(false));
        }
        Ok(())
    }

    /// Reads one message, handling events. `None` if `deadline` passed first.
    fn read_message(&mut self, deadline: Option<Instant>) -> Result<Option<Value>> {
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
                    let payload: Vec<u8> = self.buffer[8..8 + json_length as usize].to_vec();
                    self.buffer.drain(..total);
                    let message: Value = match serde_json::from_slice(&payload) {
                        Ok(m) => m,
                        Err(_) => continue,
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
                    return Ok(Some(message));
                }
            }
            if self.closed {
                return Err(self.closed_error(true));
            }
            let wait = match deadline {
                Some(d) => {
                    let now = Instant::now();
                    if now >= d {
                        return Ok(None);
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
    fn wait_for(&mut self, ids: &[Value], timeout: Option<Duration>) -> Result<Value> {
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
                Some(Value::Array(responses)) => {
                    if responses.iter().any(|r| ids.contains(&r["id"])) {
                        return Ok(Value::Array(responses));
                    }
                }
                Some(response) => {
                    let id = &response["id"];
                    if id.is_null() || ids.contains(id) {
                        return Ok(response);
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

    pub fn len(&self) -> usize {
        self.requests.len()
    }

    pub fn is_empty(&self) -> bool {
        self.requests.is_empty()
    }
}

/// A path as kst wants it: absolute (relative paths are relative to this program,
/// not to kst).
pub fn path(p: impl AsRef<Path>) -> Value {
    let p = p.as_ref();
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
