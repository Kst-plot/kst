//! Streaming data into kst: IPC data sources (devel-docs/ipc_protocol.md, section 11).
//!
//! A producer opens a source `IPC:<name>` with a fixed frame layout, then
//! sends groups of complete frames. kst shows it as a data source like a
//! growing file; vectors, matrices, scalars and strings are made on it as on
//! any other.
//!
//! ```no_run
//! use kstrs::{Client, Dtype, StartOptions};
//!
//! let mut k = Client::connect_or_start(Some("sim"), StartOptions::default())?;
//! let mut s = k.stream("sim1")
//!     .field("t").units("Time", "s")
//!     .field_spf("x", 10, Dtype::F4).units("Position", "m")
//!     .scalar("gain", 2.5)
//!     .buffer_frames(1_000_000)
//!     .open()?;
//! let (mut t, mut x) = (vec![0.0f64; 1], vec![0.0f32; 10]);
//! for step in 0..1000 {
//!     t[0] = step as f64 * 0.01;
//!     for (i, v) in x.iter_mut().enumerate() { *v = (t[0] + i as f64 * 0.001).sin() as f32; }
//!     s.push(1).values("t", &t).values("x", &x).send()?;
//! }
//! s.close()?;     // or drop it: the data stays in kst
//! # Ok::<(), kstrs::Error>(())
//! ```

use std::collections::{HashMap, VecDeque};
use std::path::{Path, PathBuf};

use serde_json::{json, Map, Value};

use crate::array::{Array, Element};
use crate::error::{Error, KstError, Result};
use crate::Client;

/// Appends sent but not yet answered, at most.
const IN_FLIGHT: usize = 8;
/// A group bigger than this is sent as several appends of whole frames.
const SPLIT_BYTES: usize = 16 << 20;

/// The type a field's samples are kept in, in kst and on the wire.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Dtype {
    F8,
    F4,
    I8,
    I4,
    I2,
    I1,
    U8,
    U4,
    U2,
    U1,
}

impl Dtype {
    /// The protocol's name, e.g. `"f8"`.
    pub fn name(self) -> &'static str {
        match self {
            Dtype::F8 => "f8",
            Dtype::F4 => "f4",
            Dtype::I8 => "i8",
            Dtype::I4 => "i4",
            Dtype::I2 => "i2",
            Dtype::I1 => "i1",
            Dtype::U8 => "u8",
            Dtype::U4 => "u4",
            Dtype::U2 => "u2",
            Dtype::U1 => "u1",
        }
    }

    /// Bytes per sample.
    pub fn size(self) -> usize {
        match self {
            Dtype::F8 | Dtype::I8 | Dtype::U8 => 8,
            Dtype::F4 | Dtype::I4 | Dtype::U4 => 4,
            Dtype::I2 | Dtype::U2 => 2,
            Dtype::I1 | Dtype::U1 => 1,
        }
    }

    // Appends `v` converted to this type (`as` rules: saturating, NaN to 0 for integers).
    fn put(self, v: f64, out: &mut Vec<u8>) {
        match self {
            Dtype::F8 => out.extend_from_slice(&v.to_le_bytes()),
            Dtype::F4 => out.extend_from_slice(&(v as f32).to_le_bytes()),
            Dtype::I8 => out.extend_from_slice(&(v as i64).to_le_bytes()),
            Dtype::I4 => out.extend_from_slice(&(v as i32).to_le_bytes()),
            Dtype::I2 => out.extend_from_slice(&(v as i16).to_le_bytes()),
            Dtype::I1 => out.extend_from_slice(&(v as i8).to_le_bytes()),
            Dtype::U8 => out.extend_from_slice(&(v as u64).to_le_bytes()),
            Dtype::U4 => out.extend_from_slice(&(v as u32).to_le_bytes()),
            Dtype::U2 => out.extend_from_slice(&(v as u16).to_le_bytes()),
            Dtype::U1 => out.extend_from_slice(&(v as u8).to_le_bytes()),
        }
    }
}

// Samples in a field's dtype: copied as they are when the types agree, else converted
// through f64 (so 64-bit integers beyond 2^53 lose precision).
fn encode<T: Element>(values: &[T], dtype: Dtype, out: &mut Vec<u8>) {
    out.reserve(values.len() * dtype.size());
    if T::DTYPE == dtype.name() {
        for &v in values {
            v.put_le(out);
        }
    } else {
        for &v in values {
            dtype.put(v.to_f64(), out);
        }
    }
}

#[derive(Debug, Clone)]
struct FieldSpec {
    name: String,
    dtype: Dtype,
    spf: usize,
    matrix: bool,
    extra: Map<String, Value>,
}

/// Describes a stream before it is opened: [`Client::stream`]. Field options
/// ([`units`](StreamBuilder::units), [`axes`](StreamBuilder::axes),
/// [`geometry`](StreamBuilder::geometry)) apply to the field added last.
#[derive(Debug, Clone)]
pub struct StreamBuilder {
    socket: PathBuf,
    name: String,
    fields: Vec<FieldSpec>,
    scalars: Map<String, Value>,
    strings: Map<String, Value>,
    buffer: Option<Value>,
}

impl StreamBuilder {
    pub(crate) fn new(socket: &Path, name: &str) -> StreamBuilder {
        StreamBuilder {
            socket: socket.to_path_buf(),
            name: name.into(),
            fields: Vec::new(),
            scalars: Map::new(),
            strings: Map::new(),
            buffer: None,
        }
    }

    /// A vector field of `f8`, one sample per frame.
    pub fn field(self, name: &str) -> StreamBuilder {
        self.field_spf(name, 1, Dtype::F8)
    }

    /// A vector field of `spf` samples per frame, kept as `dtype`.
    pub fn field_spf(mut self, name: &str, spf: usize, dtype: Dtype) -> StreamBuilder {
        self.fields.push(FieldSpec { name: name.into(), dtype, spf, matrix: false, extra: Map::new() });
        self
    }

    /// A matrix field: one matrix per frame, of any size, kept as `dtype`.
    pub fn matrix(mut self, name: &str, dtype: Dtype) -> StreamBuilder {
        self.fields.push(FieldSpec { name: name.into(), dtype, spf: 1, matrix: true, extra: Map::new() });
        self
    }

    fn last(&mut self, what: &str) -> Option<&mut FieldSpec> {
        let f = self.fields.last_mut();
        if f.is_none() {
            eprintln!("kstrs: {} before any field; ignored", what);
        }
        f
    }

    /// Quantity and units of the last field (of a matrix: of its values), for labels
    /// such as `Position [m]`.
    pub fn units(mut self, quantity: &str, units: &str) -> StreamBuilder {
        if let Some(f) = self.last("units") {
            f.extra.insert("quantity".into(), json!(quantity));
            f.extra.insert("units".into(), json!(units));
        }
        self
    }

    /// Quantity and units of the last matrix field's x and y axes.
    pub fn axes(mut self, x_quantity: &str, x_units: &str, y_quantity: &str, y_units: &str) -> StreamBuilder {
        if let Some(f) = self.last("axes") {
            for (k, v) in [("x_quantity", x_quantity), ("x_units", x_units), ("y_quantity", y_quantity), ("y_units", y_units)] {
                f.extra.insert(k.into(), json!(v));
            }
        }
        self
    }

    /// Geometry of the last matrix field: position of pixel (0, 0) and pixel size.
    /// Default 0, 0, 1, 1.
    pub fn geometry(mut self, x_min: f64, y_min: f64, x_step: f64, y_step: f64) -> StreamBuilder {
        if let Some(f) = self.last("geometry") {
            for (k, v) in [("x_min", x_min), ("y_min", y_min), ("x_step", x_step), ("y_step", y_step)] {
                f.extra.insert(k.into(), json!(v));
            }
        }
        self
    }

    /// A static scalar, fixed for the run.
    pub fn scalar(mut self, name: &str, value: f64) -> StreamBuilder {
        self.scalars.insert(name.into(), crate::float(value));
        self
    }

    /// A static string, fixed for the run.
    pub fn string(mut self, name: &str, value: &str) -> StreamBuilder {
        self.strings.insert(name.into(), json!(value));
        self
    }

    /// Keep the newest `frames` frames.
    pub fn buffer_frames(mut self, frames: u64) -> StreamBuilder {
        self.buffer = Some(json!({"frames": frames}));
        self
    }

    /// Keep the newest frames whose samples fit in `bytes` bytes. The default is
    /// 1 GiB, or a quarter of kst's machine's RAM if that is smaller.
    pub fn buffer_bytes(mut self, bytes: u64) -> StreamBuilder {
        self.buffer = Some(json!({"bytes": bytes}));
        self
    }

    /// Opens (or re-initializes: a new run) the source on a connection of its own,
    /// which becomes the source's producer.
    pub fn open(self) -> Result<Stream> {
        if self.fields.is_empty() {
            return Err(Error::InvalidArgument("a stream needs at least one field".into()));
        }
        let mut fields = Vec::new();
        for f in &self.fields {
            let mut o = f.extra.clone();
            o.insert("name".into(), json!(f.name));
            o.insert("dtype".into(), json!(f.dtype.name()));
            if f.matrix {
                o.insert("matrix".into(), json!(true));
            } else {
                o.insert("spf".into(), json!(f.spf));
            }
            fields.push(Value::Object(o));
        }
        let mut params = json!({"name": self.name, "fields": fields});
        if !self.scalars.is_empty() {
            params["scalars"] = Value::Object(self.scalars.clone());
        }
        if !self.strings.is_empty() {
            params["strings"] = Value::Object(self.strings.clone());
        }
        if let Some(b) = &self.buffer {
            params["buffer"] = b.clone();
        }
        let mut conn = Client::connect_path(&self.socket)?;
        let r = conn.request("stream.open", params.clone())?;
        let index = self.fields.iter().enumerate().map(|(i, f)| (f.name.clone(), i)).collect();
        Ok(Stream {
            conn,
            params,
            name: self.name,
            fields: self.fields,
            index,
            run: r["run"].as_i64().unwrap_or(0),
            data_source: r["data_source"].as_str().unwrap_or("").to_string(),
            buffer: r["buffer"].clone(),
            frame_count: 0,
            in_flight: VecDeque::new(),
            error: None,
        })
    }
}

/// A producer of an IPC data source, on its own connection to kst. Made by
/// [`StreamBuilder::open`]. Dropping it sends what is pending and closes the
/// connection; the data stays in kst.
pub struct Stream {
    conn: Client,
    /// The `stream.open` params, for [`Stream::reopen`].
    params: Value,
    name: String,
    fields: Vec<FieldSpec>,
    index: HashMap<String, usize>,
    run: i64,
    data_source: String,
    buffer: Value,
    frame_count: i64,
    in_flight: VecDeque<u64>,
    error: Option<Error>,
}

// One field's samples for a group: vector bytes, or one (height, width, bytes) per frame.
enum Part {
    Vector(Vec<u8>),
    Matrices(Vec<(usize, usize, Vec<u8>)>),
}

/// One group of `n` complete frames: [`Stream::push`]. Give every field, then
/// [`send`](Push::send).
pub struct Push<'a> {
    stream: &'a mut Stream,
    frames: usize,
    parts: Vec<Option<Part>>,
    error: Option<Error>,
}

impl<'a> Push<'a> {
    fn fail(&mut self, message: String) {
        if self.error.is_none() {
            self.error = Some(Error::InvalidArgument(message));
        }
    }

    fn field(&mut self, name: &str, matrix: bool) -> Option<usize> {
        match self.stream.index.get(name) {
            Some(&i) if self.stream.fields[i].matrix == matrix => Some(i),
            Some(_) => {
                let what = if matrix { "a vector field: use values()" } else { "a matrix field: use matrix()" };
                self.fail(format!("{:?} is {}", name, what));
                None
            }
            None => {
                self.fail(format!("stream {:?} has no field {:?}", self.stream.name, name));
                None
            }
        }
    }

    /// A vector field's samples: `n × spf` values, converted to the field's dtype.
    pub fn values<T: Element>(mut self, field: &str, values: &[T]) -> Push<'a> {
        if let Some(i) = self.field(field, false) {
            let want = self.frames * self.stream.fields[i].spf;
            if values.len() != want {
                self.fail(format!("{:?}: {} values for {} frames of {} samples", field, values.len(), self.frames, want / self.frames.max(1)));
            } else {
                let mut bytes = Vec::new();
                encode(values, self.stream.fields[i].dtype, &mut bytes);
                self.parts[i] = Some(Part::Vector(bytes));
            }
        }
        self
    }

    /// Matrices of a matrix field: `values` holds one or more `height × width`
    /// matrices, row 0 first (at the field's `y_min`), converted to the field's
    /// dtype. Call it again for frames whose matrices have another size; the frames
    /// given must add up to `n`.
    pub fn matrix<T: Element>(mut self, field: &str, values: &[T], height: usize, width: usize) -> Push<'a> {
        if let Some(i) = self.field(field, true) {
            let size = height * width;
            if size == 0 || values.len() % size != 0 {
                self.fail(format!("{:?}: {} values do not make {}×{} matrices", field, values.len(), height, width));
                return self;
            }
            let dtype = self.stream.fields[i].dtype;
            let mut list = match self.parts[i].take() {
                Some(Part::Matrices(l)) => l,
                _ => Vec::new(),
            };
            for m in values.chunks_exact(size) {
                let mut bytes = Vec::new();
                encode(m, dtype, &mut bytes);
                list.push((height, width, bytes));
            }
            self.parts[i] = Some(Part::Matrices(list));
        }
        self
    }

    /// Sends the group. It does not wait for kst's answer: up to 8 groups are in
    /// flight, and an error from an earlier one is returned here or by
    /// [`Stream::flush`]. Blocks while kst cannot keep up (the socket is full).
    pub fn send(mut self) -> Result<()> {
        if let Some(e) = self.error.take() {
            return Err(e);
        }
        for (i, p) in self.parts.iter().enumerate() {
            match p {
                None => {
                    return Err(Error::InvalidArgument(format!("field {:?} was not given", self.stream.fields[i].name)));
                }
                Some(Part::Matrices(l)) if l.len() != self.frames => {
                    return Err(Error::InvalidArgument(format!(
                        "{:?}: {} matrices for {} frames",
                        self.stream.fields[i].name,
                        l.len(),
                        self.frames
                    )));
                }
                _ => {}
            }
        }
        let parts: Vec<Part> = self.parts.into_iter().map(|p| p.unwrap()).collect();
        self.stream.send_group(self.frames, parts)
    }
}

impl Stream {
    /// The source's name (`<name>` of `IPC:<name>`).
    pub fn name(&self) -> &str {
        &self.name
    }

    /// Handle of the session's `IPC:<name>` data source when the stream was opened.
    pub fn data_source(&self) -> &str {
        &self.data_source
    }

    /// The run this producer started (grows at each `open` of the source).
    pub fn run(&self) -> i64 {
        self.run
    }

    /// The buffer size kst reported: `{"frames": n|null, "bytes": n|null}`.
    pub fn buffer(&self) -> &Value {
        &self.buffer
    }

    /// Frames kst had received at the last answer read (see [`Stream::flush`]).
    pub fn frame_count(&self) -> i64 {
        self.frame_count
    }

    /// Starts a group of `n` complete frames.
    pub fn push(&mut self, n: usize) -> Push<'_> {
        let count = self.fields.len();
        let error = if n == 0 { Some(Error::InvalidArgument("a group has at least one frame".into())) } else { None };
        Push { stream: self, frames: n, parts: (0..count).map(|_| None).collect(), error }
    }

    /// Waits for the answers to all groups sent; returns the first error among them.
    pub fn flush(&mut self) -> Result<()> {
        while !self.in_flight.is_empty() {
            self.read_answer()?;
        }
        match self.error.take() {
            Some(e) => Err(e),
            None => Ok(()),
        }
    }

    /// Opens the stream again, on a new connection to the kst that `client` is connected to:
    /// after [`Client::reconnect`] (kst restarted), or to start a new run. The source starts
    /// again with run and frame numbers from 0 (section 11.2); what was pending is dropped.
    pub fn reopen(&mut self, client: &Client) -> Result<()> {
        let mut conn = Client::connect_path(client.socket())?;
        let r = conn.request("stream.open", self.params.clone())?;
        // The old connection is replaced without flushing: its kst may be gone.
        let _ = std::mem::replace(&mut self.conn, conn);
        self.run = r["run"].as_i64().unwrap_or(0);
        self.data_source = r["data_source"].as_str().unwrap_or("").to_string();
        self.buffer = r["buffer"].clone();
        self.frame_count = 0;
        self.in_flight.clear();
        self.error = None;
        Ok(())
    }

    /// Sends what is pending, stops producing (the data stays in kst) and closes the
    /// connection.
    pub fn close(mut self) -> Result<()> {
        let flushed = self.flush();
        let closed = self.conn.request("stream.close", json!({"name": self.name}));
        flushed?;
        closed.map(|_| ())
    }

    // Bytes a frame range of the group takes.
    fn group_bytes(parts: &[Part], from: usize, to: usize, fields: &[FieldSpec]) -> usize {
        parts
            .iter()
            .zip(fields)
            .map(|(p, f)| match p {
                Part::Vector(_) => (to - from) * f.spf * f.dtype.size(),
                Part::Matrices(l) => l[from..to].iter().map(|m| m.2.len()).sum(),
            })
            .sum()
    }

    fn send_group(&mut self, frames: usize, parts: Vec<Part>) -> Result<()> {
        if let Some(e) = self.error.take() {
            return Err(e);
        }
        // Whole frames, at most SPLIT_BYTES per append (at least one frame each).
        let mut from = 0;
        while from < frames {
            let mut to = from + 1;
            let mut step = 1;
            while to < frames {
                let next = (to + step).min(frames);
                if Stream::group_bytes(&parts, from, next, &self.fields) > SPLIT_BYTES {
                    if step == 1 {
                        break;
                    }
                    step = 1;
                    continue;
                }
                to = next;
                step *= 2;
            }
            self.send_append(&parts, from, to)?;
            from = to;
        }
        Ok(())
    }

    fn send_append(&mut self, parts: &[Part], from: usize, to: usize) -> Result<()> {
        let n = to - from;
        let mut arrays = Vec::new();
        let mut data = Map::new();
        for (p, f) in parts.iter().zip(&self.fields) {
            let dtype = f.dtype.name();
            let value = match p {
                Part::Vector(bytes) => {
                    let s = f.spf * f.dtype.size();
                    let a = Array::from_bytes(dtype, vec![n * f.spf], bytes[from * s..to * s].to_vec())?;
                    let r = a.reference(arrays.len());
                    arrays.push(a);
                    r
                }
                Part::Matrices(l) => {
                    let ms = &l[from..to];
                    if ms.iter().all(|m| m.0 == ms[0].0 && m.1 == ms[0].1) {
                        let mut bytes = Vec::with_capacity(ms.iter().map(|m| m.2.len()).sum());
                        for m in ms {
                            bytes.extend_from_slice(&m.2);
                        }
                        let a = Array::from_bytes(dtype, vec![n, ms[0].0, ms[0].1], bytes)?;
                        let r = a.reference(arrays.len());
                        arrays.push(a);
                        r
                    } else {
                        let mut list = Vec::new();
                        for m in ms {
                            let a = Array::from_bytes(dtype, vec![m.0, m.1], m.2.clone())?;
                            list.push(a.reference(arrays.len()));
                            arrays.push(a);
                        }
                        Value::Array(list)
                    }
                }
            };
            data.insert(f.name.clone(), value);
        }
        while self.in_flight.len() >= IN_FLIGHT {
            self.read_answer()?;
        }
        let id = self.conn.new_id();
        let message = json!({"jsonrpc": "2.0", "id": id, "method": "stream.append",
                             "params": {"name": self.name, "frames": n, "data": data}});
        self.conn.send_with(&message, &arrays)?;
        self.in_flight.push_back(id);
        // Take in answers already there, without waiting.
        while !self.in_flight.is_empty() {
            match self.conn.read_message(Some(std::time::Instant::now()))? {
                Some((response, _)) => self.take_answer(&response),
                None => break,
            }
        }
        match self.error.take() {
            Some(e) => Err(e),
            None => Ok(()),
        }
    }

    fn read_answer(&mut self) -> Result<()> {
        // Appends never wait for kst's GUI, so an answer comes as fast as kst reads.
        match self.conn.read_message(None)? {
            Some((response, _)) => {
                self.take_answer(&response);
                Ok(())
            }
            None => Err(Error::Timeout),
        }
    }

    fn take_answer(&mut self, response: &Value) {
        let id = response["id"].as_u64();
        if let Some(pos) = id.and_then(|id| self.in_flight.iter().position(|&x| x == id)) {
            self.in_flight.remove(pos);
        }
        if let Some(e) = response.get("error") {
            if self.error.is_none() {
                self.error = Some(Error::Kst(KstError::from_json(e)));
            }
        } else if let Some(n) = response["result"]["frame_count"].as_i64() {
            self.frame_count = self.frame_count.max(n);
        }
    }
}

impl Drop for Stream {
    fn drop(&mut self) {
        // Let kst take in what was sent before the connection closes.
        let _ = self.flush();
    }
}

impl Client {
    /// Describes an IPC data source `IPC:<name>` to produce (see [`StreamBuilder`]).
    /// The stream gets a connection of its own to this kst, so this client stays free
    /// for control calls.
    pub fn stream(&self, name: &str) -> StreamBuilder {
        StreamBuilder::new(self.socket(), name)
    }

    /// The IPC data sources in this kst: `stream.list`.
    pub fn streams(&mut self) -> Result<Vec<Value>> {
        let r = self.request("stream.list", json!({}))?;
        Ok(r["streams"].as_array().cloned().unwrap_or_default())
    }

    /// Frees an IPC data source's data now: `stream.delete`.
    pub fn delete_stream(&mut self, name: &str) -> Result<()> {
        self.request("stream.delete", json!({"name": name})).map(|_| ())
    }
}
