# Kst IPC Protocol

Status: phase 1 **reviewed 2026-12-05** (protocol version `0.1`); phase 2
additions (binary attachments, array values, editable vectors and matrices,
images, export; protocol version `0.2`) **reviewed 2026-12-10**; phase 1b
additions (data-object plugins, spectrograms; protocol version `0.3`)
**reviewed 2026-12-10** (section 8.2). Phase 3 additions (live updates:
notifications for polling, temporary objects, `replace`, notifications,
the event monitor; protocol version `0.4`; section 10) **reviewed 2026-12-14**.
Phase 4 additions (streams; protocol version `0.5`; section 11) **reviewed
2026-12-15**. Phase 5 additions (interaction: client actions, view events,
range-limited curve data, session scripts; protocol version `0.6`; section
12) **reviewed 2026-12-15**. Phase 6 additions (view items, shared-axis
boxes, the rest of the plot dialog, data source options, the data range;
client asyncio, `reconnect()`, Jupyter display and `pykst.pyplot`; protocol
version `0.7`; section 13) **reviewed 2026-12-16**.
**Protocol `1.0` (2026-12-18), the first stable version**, released with
kst 3.3.0: protocol `0.7` as it stood, declared final. From 1.0 on the
compatibility rule of section 5.1 holds: a `1.x` server speaks every older
`1.m`, and new features come only as additions that clients find through
`describe`. The `0.x` versions were development versions, never released;
everything marked *(since 0.x)* below is part of 1.0.
See `devel-docs/ipc_plan.md` for the design and its rationale.

This document is the normative description. The kst server, the Python client
(`pykst`) and the Rust client (`kstrs`) are built against it; where they
disagree with it, they are wrong (or this document is, and gets fixed first).

Sections marked *(phase N)* describe things reserved now so that later phases
do not change what phase 1 defines, but which are not implemented in phase 1.

---

## 1. Transport

- **Unix domain stream socket** (`AF_UNIX`, `SOCK_STREAM`). On the kst side
  it is a `QLocalServer`; clients need nothing but a plain socket.
- One connection is one client. A client may open several connections; they
  are independent.
- Everything a connection sends or receives is a sequence of **frames**.

### 1.1 Socket location and discovery

| What | Where |
|---|---|
| Runtime directory | `$XDG_RUNTIME_DIR/kst/`; if `XDG_RUNTIME_DIR` is unset, `/tmp/kst-<uid>/` |
| Listed session | `<runtime dir>/<pid>.sock` |
| Private (client-owned) session | any path given with `--ipc-socket <path>`; nothing in the runtime directory |

- kst creates the runtime directory with mode `0700` if it is missing. If it
  exists, kst checks it is owned by the user and not group/world accessible,
  and refuses to listen otherwise (logged as an error; kst keeps running
  without IPC).
- The socket itself is created with `QLocalServer::UserAccessOption`
  (mode `0700` on Linux).
- kst also checks the peer's uid (`SO_PEERCRED`) on each connection and closes
  connections from other users.
- kst removes its socket on normal exit. A `*.sock` whose pid is not running,
  or that refuses connections, is **stale**: clients ignore it, and kst
  deletes stale sockets in the runtime directory at startup.
- kst sets `KST_SESSION=<socket path>` in the environment of processes it
  launches, among them the session scripts of section 12.4 (*since 0.6*).

**Discovery** (done by the client library, not by the protocol): list
`<runtime dir>/*.sock`, skip stale ones, connect, `hello`, read the session
info from the `hello` result, close. The resolution order of
`connect()` is in `ipc_plan.md` ("Session discovery").

### 1.2 Command-line options (kst side)

| Option | Meaning |
|---|---|
| `--session-name <name>` | session name reported by `hello` / `session.info` (default: the `.kst` file's base name, or `kst`). Replaces the old `--serverName`. |
| `--ipc-socket <path>` | listen on `<path>` only; the session is **private** (not in the runtime directory, not listed). |
| `--ipc-owned` | with `--ipc-socket`: the first client to connect owns the session; kst exits when that connection closes, or after 30 s if nobody connects. |
| `--headless` | no display: implies `QT_QPA_PLATFORM=offscreen` and non-interactive mode (no dialogs, see `interactive.h`). |
| `--no-ipc` | do not listen at all. |
| `--run-session-scripts` | run the session scripts of every session loaded without asking, as *Run Once* (*since 0.6*, section 12.4.5). |

A client's `start(headless=True)` runs
`kst --headless --ipc-socket <tmpdir>/kst.sock --ipc-owned`, where `<tmpdir>`
is a fresh `0700` directory the client creates, and waits up to 30 s for the
socket to accept a connection (failing early, with kst's stderr, if the
process exits).

### 1.3 Remote use

Forward the socket with ssh (`ssh -L ./kst.sock:/run/user/1000/kst/4711.sock host`)
and connect to the local path. Nothing in the protocol is aware of this.

---

## 2. Framing

```
frame   = length:u32le  json_length:u32le  json:bytes[json_length]  blobs:bytes[length - 4 - json_length]
```

- `length` is the number of bytes after the `length` field itself, i.e.
  `4 + json_length + len(blobs)`.
- `json` is one UTF-8 encoded JSON text (no BOM): a JSON-RPC message or a
  batch (section 3).
- `blobs` is the binary attachment area (section 9). It is empty
  (`length == 4 + json_length`) unless the JSON refers to blobs.
- All integers in the framing are **little-endian**.
- Limits (reported in the `hello` result): `max_json_length` 64 MiB,
  `max_frame_length` 1 GiB. A frame over a limit, a `json_length` greater
  than `length - 4`, or JSON that is not valid UTF-8 is a **framing error**:
  kst sends one `protocol_error` notification (section 3.4) and closes the
  connection. JSON that is well-framed but does not parse is not a framing
  error: it is answered with a `parse_error` response and the connection
  stays open.

Clients and kst must cope with frames split across or coalesced within
socket reads; that is what the length prefix is for.

---

## 3. Messages: JSON-RPC 2.0

Messages follow [JSON-RPC 2.0](https://www.jsonrpc.org/specification) with
these restrictions:

- `"jsonrpc": "2.0"` is required in every message, both directions.
- `params` is always a JSON **object** (named parameters), or absent when a
  method takes none. Positional (array) params are rejected with
  `invalid_params`.
- `id` is a non-negative integer or a string, chosen by the client, unique
  among that connection's requests that have not been answered yet.
- Responses may arrive **out of order** relative to requests (section 6: some
  methods are answered by the I/O thread without queueing). Clients match
  responses to requests by `id`.
- Client→server **notifications** (requests without `id`) are executed and
  never answered; errors are only logged. Clients should not need them.
- Server→client messages without `id` are **events** (section 3.4).

### 3.1 Request / response

```json
{"jsonrpc": "2.0", "id": 7, "method": "object.get",
 "params": {"handle": "V3", "props": ["name", "length"]}}
```
```json
{"jsonrpc": "2.0", "id": 7,
 "result": {"handle": "V3", "type": "data_vector",
            "props": {"name": "gyro_x", "length": 10000}}}
```

A method with nothing to return returns `{}` (never `null`), so that fields
can be added later.

### 3.2 Errors

```json
{"jsonrpc": "2.0", "id": 8,
 "error": {"code": -32602, "message": "object.set: property 'line_width' must be a number, got \"thick\"",
           "data": {"name": "invalid_params", "method": "object.set",
                    "object": "C2", "param": "line_width",
                    "hint": "line_width is a float in pixels"}}}
```

- `code` is an integer (JSON-RPC requires one). `data.name` is the stable
  snake_case name of the code; clients map **`data.name`** (not `message`) to
  exception types. `message` is for humans and may change.
- `data` always has `name`; the other members are present when they apply:
  `method`, `object` (handle), `param` (parameter or property name), `hint`,
  and code-specific members listed below.

| code | `data.name` | meaning | extra `data` |
|---|---|---|---|
| -32700 | `parse_error` | the frame's JSON does not parse | |
| -32600 | `invalid_request` | not a valid JSON-RPC request (missing `method`, positional params, ...) | |
| -32601 | `unknown_method` | no such RPC method, or no such object method in `object.call` | |
| -32602 | `invalid_params` | a parameter or property is missing, unknown, read-only, of the wrong type, or out of range | |
| -32603 | `internal` | a bug in kst | |
| 1 | `version_mismatch` | `hello`: no common protocol version | `server_version`, `client_versions` |
| 2 | `hello_required` | a request other than `hello`/`ping` before a successful `hello` | |
| 3 | `no_such_object` | handle not found, or of the wrong type for this use | `handle` |
| 4 | `no_such_type` | `type` names no known type, or one that cannot be created | `type` |
| 5 | `operation_failed` | kst could not do it: bad equation, file will not open or save, export failed, ... | `detail` (kst's own error text, if any) |
| 6 | `data_source_error` | a data source cannot be opened, or has no such field | `file`, `field` |
| 7 | `in_use` | `object.delete` of an object that others use, without `cascade` | `used_by`: list of handles |
| 8 | `blocked` | the request would wait for a modal dialog and `$if_blocked` was `"fail"` (interim; section 6.3) | `reason`, `dialog` |
| 9 | `cancelled` | removed from the queue by `cancel` before it started | |
| 10 | `dependency_failed` | in a batch, a `$ref` (section 3.3) points at a request that failed | `ref` |

The code set is deliberately small. New codes are added only with a minor
protocol version bump; clients map unknown codes to a generic `KstError`.

### 3.3 Batches

A batch is a JSON array of requests in one frame, answered by one frame
holding an array of the responses (in any order; no response for
notifications; per JSON-RPC, an empty batch is an `invalid_request`).

kst gives batches two guarantees beyond JSON-RPC:

1. **Contiguous execution.** All requests of a batch run one after the other
   on the GUI thread, in array order, with no other client's request, no
   update cycle and no repaint in between. A layout built in one batch
   appears at once.
2. **References to earlier results.** Anywhere in `params`, the object
   `{"$ref": <id>}` is replaced, before the request runs, by the `handle`
   member of the result of the request with that `id` *earlier in the same
   batch*. If that request failed, the referring request fails with
   `dependency_failed` and does not run. Other requests still run
   (no implicit abort).

```json
[{"jsonrpc": "2.0", "id": 1, "method": "object.create",
  "params": {"type": "data_source", "props": {"file": "/data/sim.dat"}}},
 {"jsonrpc": "2.0", "id": 2, "method": "object.create",
  "params": {"type": "data_vector", "props": {"data_source": {"$ref": 1}, "field": "t"}}},
 {"jsonrpc": "2.0", "id": 3, "method": "object.create",
  "params": {"type": "data_vector", "props": {"data_source": {"$ref": 1}, "field": "gyro_x"}}},
 {"jsonrpc": "2.0", "id": 4, "method": "object.create",
  "params": {"type": "curve", "props": {"x": {"$ref": 2}, "y": {"$ref": 3}, "color": "red"}}},
 {"jsonrpc": "2.0", "id": 5, "method": "object.create",
  "params": {"type": "plot", "props": {"tab": 0}}},
 {"jsonrpc": "2.0", "id": 6, "method": "object.call",
  "params": {"handle": {"$ref": 5}, "method": "add", "args": {"object": {"$ref": 4}}}}]
```

A batch containing `hello`, `ping` or `cancel` is an `invalid_request`
(those are connection-level; send them alone).

### 3.4 Events (server → client)

```json
{"jsonrpc": "2.0", "method": "session.closing", "params": {"reason": "quit"}}
```

Events share the connection with responses; clients set them aside while
waiting for a response. Events defined in protocol 0.1:

| method | params | when |
|---|---|---|
| `session.closing` | `{"reason": "quit"}` | kst is quitting normally; the connection closes right after. Lets clients tell a normal quit from a crash (scenario 6). |
| `protocol_error` | `{"message": ..., "detail": ...}` | a framing error; the connection closes right after. |

*(since 0.4)* `data.changed`, `ui.changed`: section 10.1. Streams (0.5) add
no events.
*(since 0.6)* `action.triggered`, `view.clicked`, `view.range_changed`:
section 12. Clients must ignore events they do not know.

---

## 4. Values

| Kind | JSON | Notes |
|---|---|---|
| `bool` | `true` / `false` | |
| `int` | number without fraction | 64-bit signed range |
| `float` | number, or one of the strings `"nan"`, `"inf"`, `"-inf"` | JSON has no non-finite numbers. kst always sends non-finite values as these strings; it accepts them (case-insensitive) wherever a `float` is expected. Integers are accepted where floats are expected. |
| `string` | string | |
| `enum` | string | snake_case value from the list in `describe`, e.g. `"dash_dot"` |
| `color` | string | accepts `"#rrggbb"`, `"#aarrggbb"` and Qt/SVG colour names (`"red"`); kst sends `"#rrggbb"`, or `"#aarrggbb"` when not opaque |
| `handle` | string | an object's short name, e.g. `"V3"`; in a batch also `{"$ref": id}` |
| `path` | string | a file path on kst's machine; see below |
| `list<T>` | array | |
| `range` | `[min, max]` | two floats |
| `point` / `size` | `[x, y]` / `[w, h]` | two floats |
| `image` | a string (a `path`), or an `array` of dtype `u1` | *(since 0.7)* an image file, given by its path on kst's machine or by its bytes; kst sends the bytes. Section 13.2.5 |
| `array` | a blob reference `{"$blob": i, "dtype": ..., "shape": [...]}`, or nested JSON arrays of numbers | numeric data: vector and matrix values, exported files. Section 9. |

**Paths:** relative paths are resolved by kst against **kst's** working
directory (reported by `session.info`). Client libraries make paths absolute
against the client's working directory before sending them when the
connection is local (not for a socket forwarded from another machine, which
the client cannot detect, so this is a client option that defaults to on).

**Handles** are kst short names (`V3`, `P2`, `DS1`), as shown in the GUI.
Prefixes: `DS` data source, `V` vector, `X` scalar, `T` string, `M` matrix,
`E` equation, `H` histogram, `S` spectrum, `G` spectrogram, `I` image,
`U` plugin, `C` curve, `P` plot, `L` legend, `D` other view items,
`A` event monitor (*since 0.4*). A handle names the same
object for as long as that object exists in this session; numbers are not
reused within a session, but after `session.open` / `session.clear` they
start over, so handles are only meaningful together with the session they
came from.

---

## 5. Methods

All methods except `hello` and `ping` require a successful `hello` on the
connection first (`hello_required`).

### 5.1 `hello`

```json
{"jsonrpc": "2.0", "id": 0, "method": "hello",
 "params": {"protocol_versions": ["1.0"],
            "client": {"name": "pykst", "version": "3.0.0", "language": "python"}}}
```
```json
{"jsonrpc": "2.0", "id": 0, "result": {
  "protocol_version": "1.0",
  "kst_version": "3.3.0",
  "instance": {"id": "4711-1764950400123", "pid": 4711, "start_time": "2026-12-05T14:00:00.123Z"},
  "session": {"name": "flight", "file": "/home/u/flight.kst", "private": false,
              "headless": false, "socket": "/run/user/1000/kst/4711.sock"},
  "client_id": 3,
  "limits": {"max_json_length": 67108864, "max_frame_length": 1073741824,
             "max_blobs": 65536}}}
```

- `client.name`: what to call this client when showing it to the user
  (*Scripts* tooltips, `ping`'s `running`, kst's log). *(since 0.6)* The
  client libraries default it to the program's name (pykst: the basename
  of `sys.argv[0]`, or the module name for `python -m`; kstrs: the basename
  of the executable), falling back to `"pykst"` / `"kstrs"` when there is
  no program (interactive Python, `python -c`, Jupyter); `connect(...,
  client_name=...)` overrides it. `client.version` and `client.language`
  describe the client library.
- `protocol_versions`: every version the client can speak. kst picks the
  highest one it also speaks, or fails with `version_mismatch` (data:
  `server_version`, `client_versions`) and keeps the connection open so the
  client can read the error.
- Compatibility rule: for `1.x` and later, a server speaking `M.n` also
  speaks every `M.m` with `m ≤ n`, so a client lists e.g. `["1.0"]` and works
  with any `1.x` server, feature-detecting through `describe`. During `0.x`
  (development only, before kst 3.3.0) every minor version was treated as
  incompatible with every other. kst 3.3.0 speaks `1.0`.
- `instance.id` changes whenever kst is restarted, even with the same pid or
  session name (scenario 10).
- `hello` may be sent again; it re-negotiates and keeps the connection.

### 5.2 `ping`

Answered **by the I/O thread**, immediately, even while the GUI thread is
busy or blocked, and never queued (so its response may overtake earlier
requests). Allowed before `hello`.

```json
{"jsonrpc": "2.0", "id": 12, "method": "ping"}
```
```json
{"jsonrpc": "2.0", "id": 12, "result": {
  "gui": {"heartbeat_age_ms": 31200,
          "running": {"client_id": 2, "client_name": "pykst", "method": "object.create",
                      "since_ms": 31150},
          "blocked": null},
  "queue": {"pending": 2, "position": 1}}}
```

- `heartbeat_age_ms`: time since the GUI thread last ran its heartbeat timer
  (every 250 ms). Small → GUI thread responsive. Large with `running` set →
  busy with a request. Large with `running` null → busy with something else
  (an update cycle, a user action).
- `running`: the request now executing on the GUI thread, if any.
- `blocked`: why queued writes are waiting, or `null`:
  `{"reason": "modal_dialog", "dialog": "Edit Vector", "since_ms": 4000}` or
  `{"reason": "nested_event_loop", "since_ms": 120}` (section 6.3).
  It is updated only when the GUI thread next tries to run a queued request:
  when one arrives, and then every 20-100 ms while requests wait. So with
  nothing queued it can be out of date: `null` although a dialog is open, or
  still set after the last waiting request was cancelled. A client (or test)
  waiting for it to change should send its request first, then poll `ping`.
- `queue.pending`: this connection's requests not yet answered.
  `queue.position`: how many requests (of all clients) run before this
  connection's next one; `0` if it is running or there is none.

### 5.3 `cancel`

Answered by the I/O thread. Removes not-yet-started requests of **this**
connection from the queue; each removed request is answered with a
`cancelled` error. A running request cannot be cancelled.

```json
{"jsonrpc": "2.0", "id": 13, "method": "cancel", "params": {"ids": [9, 10]}}
```
```json
{"jsonrpc": "2.0", "id": 13, "result": {"cancelled": [10], "not_found": [], "running": [9]}}
```

### 5.4 `describe`

Returns the type registry and the method list; the client bindings, stubs
and docs are generated from it.

```json
{"jsonrpc": "2.0", "id": 1, "method": "describe"}
```
```json
{"jsonrpc": "2.0", "id": 1, "result": {
  "protocol_version": "1.0",
  "kst_version": "3.3.0",
  "types": {
    "object": {
      "abstract": true, "inherits": null, "doc": "Base of every kst object.",
      "properties": {
        "handle": {"type": {"kind": "string"}, "access": "ro", "doc": "Short name, e.g. V3."},
        "type":   {"type": {"kind": "string"}, "access": "ro"},
        "name":   {"type": {"kind": "string"}, "access": "rw",
                   "doc": "Descriptive name. Setting it turns automatic naming off; setting \"\" turns it back on."}
      },
      "methods": {}
    },
    "vector": {
      "abstract": true, "inherits": "object", "handle_prefix": "V",
      "properties": {
        "length": {"type": {"kind": "int"}, "access": "ro"},
        "min":    {"type": {"kind": "float"}, "access": "ro"},
        "max":    {"type": {"kind": "float"}, "access": "ro"},
        "mean":   {"type": {"kind": "float"}, "access": "ro"},
        "...": "..."
      },
      "methods": {}
    },
    "data_vector": {
      "abstract": false, "inherits": "vector", "handle_prefix": "V",
      "doc": "A vector read from a field of a data source.",
      "properties": {
        "data_source": {"type": {"kind": "handle", "of": "data_source"}, "access": "rw", "required": true},
        "field":       {"type": {"kind": "string"}, "access": "rw", "required": true},
        "start":       {"type": {"kind": "int"}, "access": "rw", "default": 0,
                        "doc": "First frame. Ignored if count_from_end."},
        "num_frames":  {"type": {"kind": "int"}, "access": "rw", "default": -1,
                        "doc": "Number of frames; -1 reads to the end."},
        "count_from_end": {"type": {"kind": "bool"}, "access": "rw", "default": false},
        "skip":        {"type": {"kind": "int"}, "access": "rw", "default": 0,
                        "doc": "Read one frame in every skip; 0 reads every frame."},
        "skip_average": {"type": {"kind": "bool"}, "access": "rw", "default": false},
        "...": "..."
      },
      "methods": {}
    },
    "curve": {
      "abstract": false, "inherits": "object", "handle_prefix": "C",
      "properties": {
        "x":          {"type": {"kind": "handle", "of": "vector"}, "access": "rw", "required": true},
        "y":          {"type": {"kind": "handle", "of": "vector"}, "access": "rw", "required": true},
        "color":      {"type": {"kind": "color"}, "access": "rw"},
        "line_style": {"type": {"kind": "enum", "values": ["solid", "dash", "dot", "dash_dot", "dash_dot_dot"]},
                       "access": "rw", "default": "solid"},
        "...": "..."
      },
      "methods": {}
    },
    "plot": {
      "abstract": false, "inherits": "view_item", "handle_prefix": "P",
      "properties": {
        "x_range":     {"type": {"kind": "range"}, "access": "rw",
                        "doc": "Setting it makes the x axis fixed (x_zoom_mode becomes \"fixed\")."},
        "x_zoom_mode": {"type": {"kind": "enum", "values": ["auto", "auto_border", "fixed",
                                                             "spike_insensitive", "mean_centered"]},
                        "access": "rw"},
        "relations":   {"type": {"kind": "list", "items": {"kind": "handle", "of": "relation"}}, "access": "ro"},
        "...": "..."
      },
      "methods": {
        "add": {"doc": "Show a curve or image in this plot.", "writes": true,
                "args": {"object": {"type": {"kind": "handle", "of": "relation"}, "required": true}},
                "returns": null},
        "...": "..."
      }
    }
  },
  "methods": {
    "object.create": {"writes": true, "doc": "...",
                      "params": {"type": {"type": {"kind": "string"}, "required": true},
                                 "props": {"type": {"kind": "object"}}}},
    "...": "..."
  }}}
```

(`"...": "..."` marks elisions in this document; kst never sends it.)

**Type descriptors** (`{"kind": ...}`): `bool`, `int`, `float`, `string`,
`color`, `path`, `range`, `point`, `size`, `object` (a JSON object whose
contents the doc describes), `enum` (+ `values`), `handle` (+ `of`: a type
name; any subtype matches), `list` (+ `items`: a descriptor), `array`
(+ `ndim`: 1 or 2; section 9; *since 0.2*). Any descriptor may have
`"nullable": true`. A `handle` descriptor whose `of` is `scalar` or `string`
may have `"or_value": true` (*since 0.3*): a value may be given instead
of a handle, and kst makes a scalar or string holding it (section 8.2.2).
For `scalar` the value is a number, or `{"value": <number>}`; for `string`
it is `{"value": <string>}` (a bare JSON string is always a handle).
Reading the property always gives a handle.

**Property descriptors:** `type`; `access` (`"rw"` or `"ro"`); `required`
(must be given to `object.create`; default false); `create_only` (true if it
can be given to `object.create` but not changed by `object.set`; it can
still be read); `default` (value used when
not given at creation; absent if it depends on other things); `bulk` (true
for properties that can be large, such as a vector's `values`: `object.get`
returns them only when they are named; default false; *since 0.2*); `doc`;
`since` (protocol version that added it; absent = `0.1`); `kst_name`
(*since 0.3*, plugin inputs, outputs and settings only): kst's own name for
it, as in the plugin's dialog and the `.kst` file (section 8.2.6).

**Type descriptors** of plugin types (*since 0.3*) also have `plugin`:
kst's name of the plugin, e.g. `"Gaussian Fit"` (section 8.2).

**Method descriptors:** `args` (name → argument descriptor, like a property
descriptor without `access`), `returns` (a type descriptor or `null`),
`writes` (section 6.3), `doc`, `since`.

**`property_order`** (per type): the property names in the order kst
applies them (section 5.7), inherited ones first. JSON objects carry no
reliable key order, so `properties` cannot.

**Inheritance:** each type lists **all** its properties and methods,
inherited ones included, so a simple client never has to walk the
hierarchy; `inherits` gives the hierarchy for generators that want classes.
`abstract` types cannot be created but are valid in `handle.of`,
`object.list`, and as `type` of existing objects' ancestors.

`describe` takes an optional `{"types": ["curve", ...]}` to return only those
types.

### 5.5 `object.create`

```json
{"method": "object.create",
 "params": {"type": "data_vector",
            "props": {"data_source": "DS1", "field": "gyro_x",
                      "count_from_end": true, "num_frames": 10000, "name": "gyro x"}}}
```
→ `{"handle": "V7", "type": "data_vector"}`

- All `props` are validated before anything is created (unknown, read-only,
  wrong type, missing `required` → `invalid_params`; bad handle →
  `no_such_object`). Nothing is created if validation fails.
- On success the object exists and is configured. Its **data may still be
  loading** (data sources open and vectors read in kst's update cycle);
  values read straight after creation may be empty until the next update.
  See `session.wait_for_data` (section 5.11).
- The props given are applied in the type's `property_order` (section
  5.4), which is not necessarily the order given (section 5.7).
- **`data_source` is special:** kst keeps one data source per file. Creating
  one for a file that is already open returns the existing handle, with
  `"existing": true` in the result.
- *(since 0.4)* `temporary: true` makes an object owned by this connection,
  and `replace: true` updates an existing object instead of making a new one:
  section 10.4. Both are parameters of `object.create`, next to `type` and
  `props`, not properties.
- Creating a **view item** (`plot`, ...) needs a tab: `tab` (index, default:
  the current tab). Without `pos`/`size` the item is added to the tab's
  automatic layout, like plots created from the GUI's dialogs; with them it
  is placed at that position and size, given as fractions of the tab
  (`[0,0]` top left, `[1,1]` bottom right). `pos` is the item's centre.

### 5.6 `object.get`

```json
{"method": "object.get", "params": {"handle": "C2", "props": ["color", "line_width"]}}
```
→ `{"handle": "C2", "type": "curve", "props": {"color": "#ff0000", "line_width": 2.0}}`

- `props` omitted → every readable property of the object except `bulk`
  ones (section 5.4), which are returned only when named.
- Unknown property name → `invalid_params` (nothing returned).
- A frame-consistent snapshot: everything one `object.get` (or one batch)
  returns comes from between two update cycles.

### 5.7 `object.set`

```json
{"method": "object.set", "params": {"handle": "P1", "props": {"y_log": true, "y_range": [0.001, 10]}}}
```
→ `{}`

- All props are validated first; if any is invalid nothing is changed.
- The props are then applied **in the type's `property_order`** (from
  `describe`), not in the order given: JSON objects have no reliable key order, and
  kst's JSON parser sorts them. Where order matters the registry's order is
  the useful one (e.g. a plot's `x_range` is applied before `x_zoom_mode`, so
  both can be set at once). To force another order, send separate requests
  or a batch. If applying fails part
  way (`operation_failed`), the props applied before it stay applied; the
  error's `data.param` names the one that failed.
- Changes go through the same code path as the object's edit dialog (lock,
  set, register the change, request an update), so the GUI, dependents and
  the undo-free behaviour are the same as for a dialog's Apply.

### 5.8 `object.call`

```json
{"method": "object.call", "params": {"handle": "P1", "method": "add", "args": {"object": "C2"}}}
```
→ the method's return value, wrapped: `{"value": <returns>}`, or `{}` when
`returns` is `null`.

- `args` are named, validated against the method's `args` like props.
- Unknown method → `unknown_method` with `data.object`.

### 5.9 `object.list`

```json
{"method": "object.list", "params": {"type": "vector", "name": "gyro_x"}}
```
→ `{"objects": [{"handle": "V3", "type": "data_vector", "name": "gyro_x"}]}`

- `type` (optional): only objects of this type or a subtype. Absent → all
  objects.
- `name` (optional): only objects whose descriptive name is exactly this
  (the "lookup by descriptive name" of the plan).
- `tab` (optional, view items only): only items on this tab.
- Order: data objects in kst's object-store order, then view items tab by
  tab.

### 5.10 `object.delete`

```json
{"method": "object.delete", "params": {"handle": "V3", "cascade": false}}
```
→ `{"deleted": ["V3"]}`

- If other objects use it (a curve using a vector, a vector using a data
  source) and `cascade` is false → `in_use`, `data.used_by` lists them.
- `cascade: true` deletes them too (what the data manager's delete does), and
  `deleted` lists everything removed.
- *(since 0.7)* Deleting a view item deletes the items inside it (13.1.2)
  whatever `cascade` says; deleting a legend hides it (13.2.2); deleting a
  shared-axis box breaks it and keeps its plots (13.3).

### 5.11 `session.*`

| method | params | result | notes |
|---|---|---|---|
| `session.info` | — | `{name, pid, instance_id, file, cwd, start_time, last_focus_time, headless, private, socket, clients, export_formats, generation}` | `file` is `null` if unsaved; times are ISO 8601 UTC; `clients` is the number of connections; `export_formats` lists what `session.export` can write *(since 0.2)*. |
| `session.open` | `{file}` | `{}` | Replaces the current session (no "save changes?" question). `operation_failed` if it does not load. |
| `session.save` | `{file?}` | `{file}` | Without `file`, saves to the current file; `invalid_params` if there is none. |
| `session.clear` | — | `{}` | Like *File → New Session*, without asking. |
| `session.get` | `{props?}` | `{props}` | Session properties, below. |
| `session.set` | `{props}` | `{}` | |
| `session.tabs` | — | `{tabs: [{index, name}], current}` | Names as shown, without the `&` that marks a keyboard shortcut; `rename_tab` takes the name the same way. |
| `session.add_tab` | `{name?}` | `{index}` | The new tab becomes the current tab. |
| `session.remove_tab` | `{index}` | `{}` | Deletes the tab's view items. Removing the last tab leaves one empty tab (as the GUI does). |
| `session.rename_tab` | `{index, name}` | `{}` | |
| `session.cleanup_layout` | `{tab?, columns?}` | `{}` | *Cleanup layout* of the tab (default current); `columns` absent = automatic. |
| `session.wait_for_data` | — | `{}` | Runs a forced update cycle now (even when paused) and answers when it is done: data sources re-read, vectors read, dependents updated. Like any request it occupies the GUI thread while it runs. |
| `session.quit` | — | `{}` | Answered, then `session.closing` sent to every client, then kst exits without asking to save. |
| `session.export` | `{file?, format?, tabs?, item?, size?}` | `{files}` or `{data}`, and `format` | Section 5.12 *(since 0.2)*. |
| `session.watch` | `{data?, ui?, clicks?, ranges?}` | `{generation, serial}` | Notifications on/off: section 10.1 *(since 0.4)*; `clicks`, `ranges`: section 12.2 *(since 0.6)*. |
| `session.notify` | `{message, level?, timeout_ms?}` | `{}` | Section 10.5 *(since 0.4)*. |
| `session.scripts` | — | `{scripts}` | The session scripts and their state: section 12.4 *(since 0.6)*. |
| `session.data_range` | `{action, scale?}` | `{}` | The *Range* menu (back, forward, count from end, read to end, reload): section 13.6 *(since 0.7)*. |

`stream.open`, `stream.append`, `stream.close`, `stream.delete`, `stream.list`: section 11
*(since 0.5)*. `action.add`, `action.set`, `action.remove`, `action.list`:
section 12.1 *(since 0.6)*. `session.watch` gains `clicks` and `ranges`
(section 12.2).

Session properties (`session.get`/`set`, also listed in `describe` under the
pseudo-type `session`):

| prop | type | access |
|---|---|---|
| `name` | string | rw |
| `current_tab` | int | rw |
| `paused` | bool | rw |
| `update_period_ms` | int | rw |
| `window_state` | enum `normal`, `minimized`, `maximized`, `hidden` | rw (ignored when headless) |
| `scripts` | list of `{command, restart}` | rw (*since 0.6*, section 12.4) |

### 5.12 `session.export` *(since 0.2)*

Renders tabs to a graphics file on kst's machine, or returns the file's
bytes to the client. Nothing is ever sent to a printer.

```json
{"method": "session.export",
 "params": {"file": "/tmp/report.pdf", "tabs": [0, 1, 2], "size": [1600, 1200]}}
```
→ `{"files": ["/tmp/report.pdf"], "format": "pdf"}`

```json
{"method": "session.export", "params": {"format": "png", "tabs": [2]}}
```
→ `{"format": "png", "data": [{"$blob": 0, "dtype": "u1", "shape": [48213]}]}` + one blob

| param | type | default | meaning |
|---|---|---|---|
| `file` | path | — | Where to write. Absent → the bytes are returned as blobs. |
| `format` | string | from `file`'s suffix; `png` without `file` | `png`, `jpg`, `bmp`, `ppm`, `tiff`, ... (Qt image writers present: listed in `session.info` as `export_formats`), `svg`, `pdf`. Anything else → `invalid_params`. |
| `tabs` | list<int> | `[current tab]` | Tabs to export, in this order. |
| `item` | handle (view item) | — | Export only this item (e.g. one plot): the image is the item's rectangle on its tab, at `size` or its on-screen size. Excludes `tabs`. |
| `size` | size | the tab's (or item's) current on-screen size | Width and height: pixels for raster formats, points (1/72 in) for `pdf` and `svg`. Either may be `0`, meaning "keep the tab's aspect ratio". |

- **Several tabs:** `pdf` writes one file with one page per tab. Other
  formats write one file per tab, named `<base>_<tab name>.<ext>` like
  *File → Export as Image(s)*; `files` lists them in `tabs` order. Without
  `file`, `data` holds one blob per page or file (one for `pdf`).
- **Data:** the export draws what kst shows now. Data still loading is not
  waited for: call `session.wait_for_data` first.
- **Headless:** works the same; the on-screen size of a headless tab is
  that of kst's (invisible) window, so batch scripts should give `size`.
- **Errors:** an unknown format, a bad tab index or a zero `size` →
  `invalid_params`; a file that cannot be written (directory missing, no
  permission, disk full), or a format kst was built without (`svg`, `pdf`)
  → `operation_failed` with `detail`.
- `session.export` is a read for the execution gate (section 6.3): it changes
  nothing in the session.

---

## 6. Execution model

### 6.1 Threads

- An **I/O thread** owns the listening socket and every connection: framing,
  JSON parsing and serialization, the per-connection queues and output
  buffers. It answers `ping` and `cancel` itself.
- Every other request is handed to the **GUI thread**, runs there, and its
  response is handed back to the I/O thread to send. No kst object is
  touched off the GUI thread.

### 6.2 Ordering and fairness

- Requests of **one connection** run in the order received (a batch counts
  as one request). A request that is waiting holds back that connection's
  later requests.
- Across connections, the GUI-thread executor takes one request per
  connection in turn (round robin), so a busy client cannot starve others.
- The GUI thread runs at most one request at a time and returns to its event
  loop between requests, so painting, user input and update cycles continue
  while a client sends many requests.
- There is no server-side request timeout. A client that gives up on a
  request uses `cancel` (if it has not started) and discards a late reply by
  its `id`.

### 6.3 Interim execution gate (modal dialogs and nested event loops)

Until kst has no nested event loops left (see `ipc_plan.md`), the executor
checks before starting each request:

- **Inside a nested event loop** (a `processEvents()` site guarded by
  `IpcGate`): nothing starts.
- **A modal edit dialog or the data wizard is open**
  (`QApplication::activeModalWidget()` is one of those types): requests with
  `writes: true` wait; reads run. File, input and message dialogs block
  nothing.

Only application-modal dialogs gate: those that grey the main window.
*Since kst 3.3 (de-modal step f) no edit dialog is modal any more*, including
those opened from the Edit/New button beside a selector, and the data wizard
is not modal either, so in practice only nested event loops (a session
loading with a missing data file, the ascii loader) hold requests back. The
modal-dialog rule stays as a safety net.

While an edit dialog is open, scripts and the dialog both change the object.
*Since kst 3.3 (de-modal step e)* the dialog follows changes made elsewhere:
fields not edited in the dialog take the new values, a field edited in the
dialog and also changed by the script is named in a bar in the dialog, and
Apply writes only the fields edited in the dialog. A script's change is
therefore never undone silently. A deleted object disables its dialog.

Reads are `hello`, `describe`, `object.get`, `object.list`, `session.info`,
`session.get`, `session.tabs`, `session.export`, `object.call` on
methods with `writes: false`, (*since 0.4*) `session.watch` and
`session.notify`, (*since 0.5*) `stream.list`, and (*since 0.6*)
`action.add`, `action.set`, `action.remove`, `action.list` and
`session.scripts`. `stream.append` is not
gated at all (section 11.4). Everything else writes. A batch writes if any of its
requests does.

A waiting request has not started: `ping` reports why (`gui.blocked`), and
`cancel` removes it cleanly. A client that prefers not to wait adds
`"$if_blocked": "fail"` to the request's `params` and gets an immediate
`blocked` error instead. (`$`-prefixed params are reserved for such
per-request options; methods ignore them otherwise. This one goes away with
the gate.)

### 6.4 Client disconnect

When a connection closes, kst drops its queued requests. A request already
running finishes; its response is discarded. If the session was started with
`--ipc-owned` and this was the owner, kst exits. *(since 0.4)* The
connection's notifications stop, and its temporary objects are deleted (section
10.4). *(since 0.5)* The streams it produced have no producer any more; their
data stays (section 11.2). *(since 0.6)* Its actions leave kst's menus and
toolbar, and its queued events are dropped (section 12).

### 6.5 Slow readers

kst buffers output per connection up to 256 MiB. A connection whose buffer
exceeds that is closed and the fact logged (scenario 9).

---

## 7. Client-side behaviour (both libraries)

Not part of the wire protocol, but required of `pykst` and `kstrs` so that
they behave the same:

- Connection errors are distinct from protocol errors: `NotRunning` (no
  socket / connection refused), `ConnectionClosed` (with
  `reason = "quit"` if `session.closing` was received, else `"crash"`, and
  `outcome_unknown = true` if a request was in flight), `Timeout`,
  `KstUnresponsive`, `StartupFailed`.
- No overall request timeout by default. If a response takes more than 2 s,
  the client pings every 3 s: no ping answer within 10 s →
  `KstUnresponsive`; GUI busy or blocked → keep waiting and log (once, then
  every 30 s) what kst reports.
- Per-call `timeout=`: on expiry, `cancel` the request and raise `Timeout`.
- Protocol errors map by `data.name` to one exception type / enum variant per
  code, all deriving from a common `KstError`.

### 7.1 kst too old to script *(since 0.2)*

kst 3.2.1 and earlier have no scripting interface of this kind (the first
release with it is 3.3.0; development builds towards it are 3.2.90 and up,
so clients treat any version >= 3.2.90 as able to script). Clients decide compatibility **only from `hello`**
whenever kst answers it (`version_mismatch` names both sides). When kst
never answers, the client finds out why:

- `start()`: if no socket has appeared after about 2 s, or none accepts a
  connection before the deadline, or the kst process exits first, the
  client runs `<kst> --version` (supported by
  every kst for 10+ years, prints e.g. `Kst 3.2.1`). If that names a version
  older than 3.2.90 the error is `KstTooOld` (a kind of `StartupFailed`):
  "kst 3.2.1 at /usr/bin/kst has no scripting interface; pykst needs kst
  3.3.0 or newer". Otherwise it is `StartupFailed` with kst's stderr, as in
  phase 1. `--version` gets a 10 s limit of its own.
- `connect()` with nothing to connect to: `NotRunning`, whose message adds
  that windows of kst older than 3.3.0 cannot be scripted (it cannot know
  whether one is open).

---

## 8. Phase-1 object types

`describe` is authoritative; this table is the intended phase-1 set, to
review the naming. All have the `object` properties (`handle`, `type`,
`name`).

| type | inherits | creatable | main properties | methods |
|---|---|---|---|---|
| `data_source` | object | yes | `file` (path, required, create-only), `source_type` (ro, plugin name), `fields`, `scalars`, `strings`, `matrices` (ro lists), `frame_count` (ro) | `field_info {field}` |
| `vector` | object | abstract | `length`, `min`, `max`, `mean` (ro) | — |
| `data_vector` | vector | yes | `data_source`, `field`, `start`, `num_frames`, `count_from_end`, `skip`, `skip_average`, `samples_per_frame` (ro) | — |
| `generated_vector` | vector | yes | `from`, `to`, `num_samples` | — |
| `scalar` | object | yes (editable) | `value` (rw; `operation_failed` unless `editable`), `editable` (ro) | — |
| `data_scalar` | scalar | yes | `data_source`, `field` | — |
| `vector_scalar` | scalar | yes | `data_source`, `field`, `frame` (`-1` = last) | — |
| `string` | object | yes (editable) | `value`, `editable` (ro), as for `scalar` | — |
| `data_string` | string | yes | `data_source`, `field` | — |
| `matrix` | object | abstract | `width`, `height`, `min`, `max` (ro) | — |
| `data_matrix` | matrix | yes | `data_source`, `field`, `x_start`, `y_start`, `x_count`, `y_count` (`-1` = to the end), `skip`, `skip_average`, `frame` | — |
| `data_object` | object | abstract | `outputs` (ro: output name → handle) | — |
| `equation` | data_object | yes | `equation`, `x`, `interpolate`; outputs `x_out`, `y_out` | — |
| `histogram` | data_object | yes | `vector`, `num_bins`, `range`, `auto_range`, `normalization` (`number`, `percent`, `fraction`, `peak_one`); outputs `bins`, `counts` | — |
| `spectrum` | data_object | yes | `vector`, `sample_rate`, `fft_length_exponent`, `average`, `apodize`, `apodize_function`, `gaussian_sigma`, `remove_mean`, `output` (`amplitude_spectral_density`, ...), `vector_units`, `rate_units`; outputs `frequency`, `spectrum` | — |
| `relation` | object | abstract | `ignore_in_auto_scale` | — |
| `curve` | relation | yes | `x`, `y`, `x_error`, `y_error`, `x_minus_error`, `y_minus_error`, `color`, `line_width`, `line_style`, `has_lines`, `has_points`, `point_type`, `point_size`, `point_density`, `has_bars`, `bar_fill_color`, `has_head`, `head_color` | — |
| `view_item` | object | abstract | `tab` (create-only), `pos` (centre), `size` | — |
| `plot` | view_item | yes | `title`, `x_label`, `y_label` (`""` = auto), `x_log`, `y_log`, `x_range`, `y_range`, `x_zoom_mode`, `y_zoom_mode`, `show_legend`, `relations` (ro) | `add {object}`, `remove {object}`, `auto_zoom` |

Data sources open with their plugin's default configuration (as from the
command line without `--ascii...` options); typed per-plugin options, listed
in `describe`, come in a later phase.
Plugins are phase 1b (section 8.2); labels, legends, boxes, lines, arrows,
pictures and shared-axis boxes are phase 6 (section 13), and so are the
options of the ASCII and ssdb sources (13.5).

### 8.1 Phase-2 additions *(since 0.2)*

| type | inherits | creatable | main properties | methods |
|---|---|---|---|---|
| `vector` | object | abstract | adds `values` (ro, bulk, `array` ndim 1, f8) | — |
| `editable_vector` | vector | yes | `values` (rw, bulk, required) | — |
| `matrix` | object | abstract | adds `values` (ro, bulk, `array` ndim 2, f8), `x_min`, `y_min`, `x_step`, `y_step` (ro) | — |
| `editable_matrix` | matrix | yes | `values` (rw, bulk, required), `x_min`, `y_min` (rw, default 0), `x_step`, `y_step` (rw, default 1) | — |
| `image` | relation | yes | `matrix` (handle, required), `has_color_map` (default true), `palette` (enum, below), `z_range` (range), `z_auto` (bool, default true), `has_contours` (default false), `num_contours` (default 10), `contour_color`, `contour_width` (int; `-1` = variable) | `z_range_spike_insensitive {fraction = 0.005}` |

**Vector `values`:** shape `[length]`. Reading a data vector gives what kst
plots (after skip/average). Floats that are NaN mark missing samples.

**Matrix `values` and layout:** shape `[height, width]`, C order, so
`values[j][i]` is the pixel at x index `i`, y index `j`, whose centre is at
`x = x_min + (i + 0.5) * x_step`, `y = y_min + (j + 0.5) * y_step`.
Row `0` is at `y_min`, i.e. at the **bottom** of a plot with the usual y
axis. (NumPy users: this is `imshow(..., origin="lower")`; an image whose
row 0 is its top row is shown upright after `values[::-1]`.)

**Replacing data in place** (`object.set` of `values`, also `x_min`, ...):
the object keeps its handle; curves and images that use it, and everything
derived from it, follow at the next update. The length or size may change.
Plot ranges are not touched: an axis whose zoom mode is `fixed` stays where
the user or script put it (use case i).

`values` is required at creation for both editable types, and must have
at least one element (kst has no empty vectors or matrices).

**Image palettes** (`palette` enum; kst's names in brackets): `grayscale`
(Kst Grayscale; the default), `red_temperature`, `spectrum`, `eos_a`,
`eos_b`, `kst_colors`, `spectrum_cyclical`, `hot_cold`.

**Image `z_range` / `z_auto`:** as for a plot axis, `z_range` is applied
before `z_auto`, and setting `z_range` turns `z_auto` off. With `z_auto` the
colour scale follows the data's min and max at every update. The method
`z_range_spike_insensitive` sets `z_range` once, ignoring the given
fraction of outliers at each end (the dialog's *Smart* button).

Images are added to plots with `plot.add`, like curves.

### 8.2 Phase-1b additions: plugins and spectrograms *(since 0.3)*

kst's data-object plugins (fits, filters and the "generic" plugins of the
*Plugins* menu; 55 in a full build) appear as **one IPC type per plugin**,
built at start-up from the plugins kst has loaded and the plugins' own lists
of inputs and outputs. (kst's built-in *Event Monitor* is left for phase 3,
where alerts are designed.) Nothing about them is hand-written in the clients:
`describe` lists them like every other type, so pykst's generated layer gets
a factory and a class per plugin (`k.gaussian_fit(x=t, y=v)`) and kstrs
creates them with its generic calls. A kst built without GSL has fewer
plugins and therefore fewer types; clients feature-detect through
`describe` as usual.

```
data_object (abstract)
└── plugin (abstract, prefix U)
    ├── fit (abstract)      gaussian_fit, linear_weighted_fit, ...
    ├── filter (abstract)   low_pass_filter, moving_average, ...
    └──                     cross_spectrum, statistics, ... (the "generic" plugins)
spectrogram (prefix G, inherits data_object)
```

| type | inherits | creatable | properties | methods |
|---|---|---|---|---|
| `plugin` | data_object | abstract | `plugin` (ro string: kst's plugin name, e.g. `"Gaussian Fit"`), `inputs` (ro object: kst input name → handle), `error` (ro string, below); plus `outputs` from `data_object` | — |
| `fit` | plugin | abstract | inputs `x`, `y`; outputs `fit`, `residuals`, `parameters`; `parameter_names` (ro list of string) | — |
| `filter` | plugin | abstract | input `vector`; output `output` | — |
| one type per plugin | fit, filter or plugin | yes | its inputs, settings and outputs (table in 8.2.7) | — |
| `spectrogram` | data_object | yes | as `spectrum` (`vector`, `sample_rate`, `average`, `fft_length_exponent`, `apodize`, `apodize_function`, `gaussian_sigma`, `remove_mean`, `output`, `vector_units`, `rate_units`) plus `window_size` (int, samples per column); output `matrix` (handle of `matrix`) | — |

#### 8.2.1 Creating and changing a plugin

```json
{"method": "object.create",
 "params": {"type": "gaussian_fit", "props": {"x": "V1", "y": "V2", "name": "peak"}}}
```
→ `{"handle": "U1", "type": "gaussian_fit"}`

- Every input is a property. Inputs are `required` unless the table gives a
  default (the default the plugin's dialog shows). Changing an input with
  `object.set` re-wires the plugin, like its dialog's Apply.
- The plugin's outputs exist from creation on and **keep their handles**
  while the plugin exists, whatever its inputs are changed to; curves and
  other objects that use them follow.
- `object.delete` of a plugin deletes its outputs too (they are part of
  it); if something uses an output, that is `in_use` unless `cascade`.
  `deleted` also lists the scalars kst made for values (8.2.2) that went
  with it.
- The type of an existing plugin cannot change (an unweighted fit does not
  turn into a weighted one): delete it and create the other type.

#### 8.2.2 Inputs

- **Vector inputs:** `handle` of `vector`. Any vector: data, generated,
  editable, or the output of another data object.
- **Scalar inputs:** `handle` of `scalar` with `or_value` (section 5.4): a
  handle, or a number. Given a number, kst makes a hidden scalar holding it
  (as typing a number into the dialog's scalar box does) and the input
  uses that. If the input already uses such a scalar and nothing else uses
  it, its value is changed instead, so a script that sets `order` again and
  again does not pile up scalars. kst removes these scalars once nothing
  uses them (the plugin was deleted, or the input was given a handle). A
  scalar given by handle is used as it is (its changes then drive the
  plugin). Defaults (table 8.2.7) are applied the same way.
- **String inputs** (only the generic filter's numerator and denominator):
  the same with strings, given as `{"value": "1;0.1"}`; a bare JSON string
  is a handle. (pykst sends a Python `str` as a value.)
- **Settings** that are not inputs (a gaussian fit's `force_offset`, a flag
  filter's `mask`, ...) are ordinary typed properties (`bool`, `int`,
  `float`). Only six plugins have any.

#### 8.2.3 Outputs

- Each output in the table is a read-only `handle` property: a `vector`,
  `scalar` or `string` like any other, usable everywhere one is (curves,
  equations, other plugins' inputs, `values` with section 9).
- `outputs` (from `data_object`) maps **kst's** output names to handles and
  is complete: it includes outputs whose number depends on the inputs.
  Fits are the case that matters: besides their fixed outputs they have one
  scalar per fitted parameter, named after it (`"A"`, `"\\sigma"`, `"x_o"`,
  `"C"` for a gaussian; a polynomial fit has `order + 1` of them).
- `fit.parameter_names` lists the fitted parameters in the order of the
  `parameters` vector, with kst's names (`["A", "\\sigma", "x_o", "C"]`).
  It is empty until the fit has been computed (the number of parameters
  can depend on the inputs).
- `covariance` (fits) is the covariance matrix flattened row by row into a
  vector of length n², n = number of parameters; except for linear fits,
  where it is (c00, c01, c11), and gradient fits, where the first element is
  the variance of the gradient.
- `fit` is the fitted curve evaluated at the samples of `x` (so a curve of
  `x` against `fit` overlays the data); `residuals` is `y - fit`.

#### 8.2.4 Computation and errors

- Like every data object, a plugin computes at kst's update cycles. Right
  after `object.create` its outputs may be empty;
  `session.wait_for_data` (section 5.11) runs the cycle, as for vectors.
- **No computation at creation.** kst's dialogs run the plugin once on
  creation and refuse to create it if that fails; `object.create` does not,
  because a script typically creates the input vectors in the same batch
  and their data is not read yet. Unknown or wrongly-typed inputs are still
  `invalid_params` / `no_such_object` as usual.
- `error` (ro string) is the plugin's message from its last computation
  (e.g. `"Error: Input Vector Sizes do not match"`), or `""` if it
  succeeded or has not run yet. On failure the outputs keep their previous
  values.

#### 8.2.5 Spectrograms

`spectrogram` is kst's built-in *Spectrogram* (the `CSD` class): the
spectrum of successive windows of `window_size` samples of `vector`, as a
matrix with one column per window. Its properties and defaults are those of
`spectrum` where they share a name; `window_size` defaults to 500 (the
dialog's default). The output `matrix` is shown with an `image`.

#### 8.2.6 Names

- **Type names** are snake_case English names fixed per plugin in kst's
  IPC code (table 8.2.7), keyed by the plugin's C++ class name, not by its
  displayed name (which may be translated). They stay the same whatever
  language kst runs in.
- **Input, output and setting names** are also fixed in that table:
  short, consistent snake_case names (`x`, `y`, `weights`, `order`, `fit`,
  `residuals`, `reduced_chi2`, ...), because kst's own names are long and
  inconsistent (`"X Vector"`, `"Vector In X"`, `"Vector One In"`,
  `"Scalar In"`, `"Avg(Y)"`). Each property's `kst_name` in `describe`
  gives kst's name, which is also the key in `inputs` and `outputs`.
- **Plugins kst does not know** (a third-party plugin, or one added to kst
  without a table entry) still appear: type name = `plugin_` + kst's plugin
  name in snake_case, property names = kst's names in snake_case
  (non-alphanumerics → `_`, `in`/`out` suffixes kept), outputs with an
  `_out` suffix if they collide with an input. Uglier, but usable without
  any code change. A test fails when a plugin built with kst has no table
  entry, so built-in plugins always get curated names.

#### 8.2.7 Plugin types

Inputs marked `#` are scalars (a number or a scalar handle); `$` strings
(a string or a string handle); unmarked inputs are vectors. Settings are
plain values. Defaults in brackets.

**Fits** (all inherit `fit`: inputs `x`, `y`; outputs `fit`, `residuals`,
`parameters`). Each `*_weighted_fit` has the same as its unweighted
sibling plus the input `weights`.

| type | kst plugin | more inputs | settings | more outputs |
|---|---|---|---|---|
| `linear_fit`, `linear_weighted_fit` | Linear [Weighted] Fit | — | — | `covariance`, `lo`, `hi`, `reduced_chi2` |
| `gradient_fit`, `gradient_weighted_fit` | Gradient [Weighted] Fit | — | — | `covariance`, `lo`, `hi`, `reduced_chi2` |
| `polynomial_fit`, `polynomial_weighted_fit` | Polynomial [Weighted] Fit | `order`# | — | `covariance`, `reduced_chi2` |
| `exponential_fit`, `exponential_weighted_fit` | Exponential [Weighted] Fit | — | — | `covariance`, `reduced_chi2` |
| `gaussian_fit`, `gaussian_weighted_fit` | Gaussian [Weighted] Fit | `offset`# [0] | `force_offset` (bool) [false]: fix the offset at `offset` instead of fitting it | `covariance`, `reduced_chi2` |
| `lorentzian_fit`, `lorentzian_weighted_fit` | Lorentzian [Weighted] Fit | — | — | `covariance`, `reduced_chi2` |
| `sinusoid_fit`, `sinusoid_weighted_fit` | Sinusoid [Weighted] Fit | `period`#, `harmonics`# | — | `covariance`, `reduced_chi2` |
| `knee_frequency_fit` | Knee Frequency Fit | `max_red_noise_frequency`# ("Max 1/f^a Freq"), `min_white_noise_frequency`#, `white_noise_c`# | — | — |

**Filters** (all inherit `filter`: input `vector`, output `output`).

| type | kst plugin | more inputs | settings |
|---|---|---|---|
| `low_pass_filter`, `high_pass_filter` | Low / High Pass Filter (Butterworth) | `order`#, `cutoff`# (as a fraction of the sample rate) | — |
| `band_pass_filter`, `band_stop_filter` | Band Pass / Stop Filter | `order`#, `central_frequency`#, `bandwidth`# | — |
| `boxcar_low_pass_filter`, `boxcar_high_pass_filter` | Boxcar Lowpass / Highpass Filter | `samples`# | `stages` (int), `sample_rate` (float) |
| `moving_average` | Moving Average | `samples`# | `weighted` (bool) [false] |
| `moving_median` | Moving Median | `samples`# | — |
| `cumulative_average` | Cumulative Average | — | — |
| `cumulative_sum` | Cumulative Sum | `scale`# (dX) | — |
| `differentiation` | Fixed Step Differentiation | `scale`# (dX) | — |
| `exponential_filter` | Exponential filter | `alpha`# | — |
| `despike_filter` | Despike Filter | `n_sigma`#, `spacing`# | — |
| `flag_filter` | Flag Filter | `flag` (vector) | `mask` (int) [0xffff], `valid_is_zero` (bool) [true] |
| `unwind_filter` | Unwind Filter | `minimum`#, `maximum`#, `step`# | — |
| `window_filter` | Window Filter | `minimum`#, `maximum`# | — |
| `shift` | Shift | `dx`# | — |

**Other plugins** (inherit `plugin`).

| type | kst plugin | inputs | outputs |
|---|---|---|---|
| `cross_spectrum` | Cross Spectrum | `vector_one`, `vector_two`, `fft_length_exponent`#, `sample_rate`# | `frequency`, `real`, `imaginary` |
| `auto_correlation` | Auto Correlation | `vector` | `lag` ("Step Value"), `correlation` |
| `cross_correlation` | Cross Correlation | `vector_one`, `vector_two` | `lag` ("Offset"), `correlation` ("C") |
| `convolve`, `deconvolve` | Convolve / Deconvolve | `vector_one`, `vector_two` | `output` |
| `periodogram` | Periodogram | `time`, `data`, `oversampling`#, `nyquist_factor`# | `frequency`, `periodogram` |
| `effective_bandwidth` | Effective Bandwidth | `x`, `y`, `min_white_noise_frequency`#, `sample_rate`#, `k`# | `white_noise_limit`, `white_noise_sigma`, `effective_bandwidth` (scalars) |
| `statistics` | Statistics | `vector` | `mean`, `minimum`, `maximum`, `variance`, `standard_deviation`, `median`, `absolute_deviation`, `skewness`, `kurtosis` (scalars) |
| `line_fit` | Line Fit | `x`, `y` | `x_interpolated`, `y_interpolated`; scalars `a`, `b`, `chi2` |
| `interpolation_linear`, `interpolation_polynomial`, `interpolation_akima`, `interpolation_akima_periodic`, `interpolation_cubic_spline`, `interpolation_cubic_spline_periodic` | Interpolation ... Spline | `x`, `y`, `x_new` ("Vector X' In") | `y_interpolated` |
| `bin` | Bin | `vector`, `bin_size`# | `bins` |
| `sync_bin` | SyncBin | `x`, `y`, `num_bins`#, `x_min`#, `x_max`# | `x_out`, `y_out`, `y_error`, `count` ("N") |
| `chop` | Chop | `vector` | `odd`, `even`, `difference`, `index` |
| `phase` | Phase | `time`, `data`, `period`#, `zero_phase`# | `phase`, `data_out` |
| `activity_level` | Activity Level | `vector`, `sampling`#, `window_width`#, `threshold`# | `activity`, `reversals`, `standard_deviation`, `denoised` |
| `lock_in` | Lock-In | `vector`, `reference` | `normalized_reference`, `result` |
| `noise_addition` | Noise Addition | `vector`, `sigma`# | `output` |
| `generic_filter` | Generic Filter | `vector`, `sample_time`#, `numerator`$, `denominator`$ | `output` |

`describe` is authoritative for defaults and docs; the table gives the
names. Fits also have their parameter scalars in `outputs` (8.2.3).

#### 8.2.8 Changes inside kst

- No change to the plugin interface. A plugin's inputs and outputs are
  listed by its objects, not by its factory, so when the registry is built
  kst makes one object of each plugin in a scratch store (without outputs)
  and asks it; the short-name counters are put back, so this costs the
  session no handles.
- Settings are described in the name table (type, default, doc) and go
  through the plugins' existing `setProperty(key, value)` and
  `saveProperties()`, so the `.kst` format is unchanged. The two gaussian
  fits gain the `setProperty` they lacked.
- `BasicPlugin`: `errorMessage()` is that of the last computation (it was
  never cleared); `parameterNames()` lists the fitted parameters.
- Plugins are loaded before the IPC registry is built, so their types are
  in it from the first `describe`.

---

## 9. Binary attachments *(since 0.2)*

Bulk numeric data travels as raw bytes in the frame's blob area (section 2),
not as JSON numbers: no temp files, no float formatting, and NaN/inf survive.

### 9.1 Blob area

```
blobs = blob*
blob  = nbytes:u64le  bytes[nbytes]  zero padding to a multiple of 8
```

- Blobs are numbered from `0` in the order they appear. A frame carries at
  most `limits.max_blobs` blobs (65536); the whole frame stays within
  `max_frame_length`.
- The padding keeps every blob 8-byte aligned relative to the start of the
  blob area, so a reader can view a blob in place.
- A blob area that does not parse (an `nbytes` running past the end, a
  non-zero padding byte, trailing bytes) is a **framing error**.

### 9.2 Blob references

In the JSON, wherever a value of kind `array` is expected:

```json
{"$blob": 0, "dtype": "f8", "shape": [480, 640]}
```

- `$blob`: the blob's index in this frame.
- `dtype`: element type, NumPy-style, always **little-endian**:

  | dtype | element |
  |---|---|
  | `f8`, `f4` | IEEE 754 double, single |
  | `i8`, `i4`, `i2`, `i1` | signed integers |
  | `u8`, `u4`, `u2`, `u1` | unsigned integers |

- `shape`: the dimensions, outermost first; data is in **C order**
  (row-major: the last index varies fastest). A 1-d value has shape `[n]`.
  `nbytes` must equal the element size times the product of `shape`.
- A blob is referred to **exactly once** per frame. In a batch, blob indices
  count across the whole frame, so each request of the batch refers to its
  own blobs. `hello`, `ping` and `cancel` take no arrays, so a frame with
  one of them carries no blobs.

Requests that break these rules (unknown dtype, wrong `nbytes`, a reference
to a missing blob, a blob referred to twice or never, a shape with the wrong
number of dimensions for the property) are answered with `invalid_params`
(`data.param` names the property); the connection stays open.

### 9.3 Arrays sent to kst

- kst converts any dtype to its own doubles on arrival (so `u2` pixels from a
  camera are sent as they are). Integers beyond 2^53 lose precision.
- **Plain JSON is accepted too**, for clients that cannot build blobs or for
  a handful of numbers: a 1-d value as an array of numbers, a 2-d value as
  an array of equal-length arrays (outer index first, as for `shape`).
  Non-finite values use the strings of section 4 (`"nan"`, ...).

### 9.4 Arrays sent by kst

- kst always sends `array` values as blobs, never as JSON numbers.
- Vector and matrix values are sent as `f8`; exported files as `u1` with
  shape `[nbytes]`.
- A response that would exceed `max_frame_length` fails with
  `operation_failed`, "too large for one frame"; nothing is sent in part.
  Data vectors can be read a frame range at a time (`read`, section 10.2).
- Events never carry blobs (protocols 0.4 and 0.5 included).

### 9.5 Example

Create an editable vector from 1000 doubles:

```
length      = 4 + json_length + 8 + 8000
json_length = len(json)
json        = {"jsonrpc": "2.0", "id": 5, "method": "object.create",
               "params": {"type": "editable_vector",
                          "props": {"values": {"$blob": 0, "dtype": "f8", "shape": [1000]}}}}
blobs       = 8000:u64le  <8000 bytes>
```

---

## 10. Live updates *(since 0.4)*

Phase 3 of `ipc_plan.md`. Decided 2026-12-14:

- **Values are polled.** A client reads what it cares about (scalars,
  strings, plot ranges, ...) with the ordinary requests: `object.get`, in one
  batch (section 3.3) for many objects. kst keeps nothing per client about
  what it has read.
- **Two coarse notifications say when polling is worthwhile**: `data.changed`
  (an update finished: new data, or objects were edited, created or
  deleted) and `ui.changed` (something in the view changed). They carry no
  values and do not say what changed. They are for efficiency only: a client
  may instead poll on its own timer and ignore them, and get the same
  answers.
- **History lives in data**, not in notifications: a data vector read by
  frame number (10.2) returns every sample since the client last read,
  however long it waited, and the event monitor keeps a count of matches
  that only grows (10.6). Something that holds only briefly between two
  polls of a *scalar* is not seen; conditions over time ("above 15 A for
  more than 2 s") are worked out from vector data (pykst offers helpers), or
  approximately in kst by polling the `min` slave scalar of a sliding-window
  vector.

### 10.1 Notifications: `session.watch`, `data.changed`, `ui.changed`

```json
{"method": "session.watch", "params": {"data": true, "ui": true}}
```
→ `{"generation": 4, "serial": 1234}`

Turns the notifications on or off for this connection (each flag given
sets that one; both are off when a client connects). The result gives the
current session generation and update serial.

```json
{"jsonrpc": "2.0", "method": "data.changed", "params": {"serial": 1235, "generation": 4}}
{"jsonrpc": "2.0", "method": "ui.changed",   "params": {"generation": 4}}
```

**`data.changed`** is sent at the end of each kst update cycle in which
anything changed: a data source has new data, a data object recomputed, an
object was edited (in a dialog, the data manager, by undo, by a script), or
data objects or primitives were created, deleted or renamed. `serial` is
kst's update serial (it grows by one or more per cycle). While data is
coming in, that is every cycle: at most kst's update rate
(`update_period_ms`), lower when the data arrives less often. With no new
data and no edits, nothing is sent.

**`ui.changed`** is sent when something a client could read from the view
changed: a plot's shown range (zoom, pan, autoscale following new data, log
mode), a view item created, deleted, edited, moved or resized, the layout,
the window size, tabs added, removed, renamed or reordered, or the current
tab. Zooming with the mouse or resizing the window change things
continuously, so it is sent at most once every 100 ms.

Both:

- **Coalesced:** each connection has one pending flag of each kind, never a
  queue. While the connection has more than 64 KiB of output the client has
  not read yet, kst sends nothing and keeps the flags set; a stuck client
  costs kst nothing that grows. A client that reads normally loses nothing,
  because the notifications carry nothing but "look again".
- **Consistent:** requests and update cycles run on the same thread, so a
  request (or batch) sent after a notification sees one consistent state,
  possibly a later one, never half an update.
- **Generation:** both carry the session generation, a number kst increases
  each time all handles become invalid: *File → New Session*,
  `session.clear`, `session.open`, or a session opened in the GUI. Handles
  start over then (section 4); `V3` may now be a different object. On a new
  generation kst sends `data.changed` and `ui.changed` (to clients watching
  them). The generation is also in `session.info`. A client that sees it
  change re-creates its objects. An object deleted by someone else shows up
  as `no_such_object` when the client next reads it.
- A client's own requests trigger notifications like anyone's.
- `session.closing` (section 3.4) is unchanged: sent to every connection when
  kst quits, watched or not.

### 10.2 Reading new data by frame: `data_vector.read`

New read-only properties of `data_vector`:

| property | type | meaning |
|---|---|---|
| `frame_start` | int | first frame of the data source now in the vector |
| `frame_end` | int | one past the last frame now in the vector |

(`start` and `num_frames` are what was asked for; these are what the vector
holds after the last update, e.g. a sliding window with `count_from_end`.)

New method of `data_vector` (`writes: false`):

```json
{"method": "object.call", "params": {"handle": "V3", "method": "read", "args": {"from_frame": 5000}}}
```
→
```json
{"value": {"from_frame": 5000, "to_frame": 5012,
           "values": {"$blob": 0, "dtype": "f8", "shape": [120]}}}
```

- Returns the vector's samples for frames `from_frame` ≤ f < `to_frame`,
  where `to_frame` is `frame_end` unless `args.to_frame` asks for less.
  `samples_per_frame` samples per frame (one per `skip` frames when the
  vector skips).
- `from_frame` before `frame_start` (data that has scrolled out of the
  vector) is moved up to `frame_start`; the result's `from_frame` says where
  the samples really start, so a client sees that it missed data.
  `from_frame` at or after `frame_end` → no samples (shape `[0]`).
  Absent `from_frame` = `frame_start`.
- Clients keep `to_frame` and pass it as the next `from_frame`; kst keeps
  nothing per client. The client libraries offer this as "values since".
- Other vectors (equation outputs, generated, editable) have no frames:
  read `values` (section 8.1) after `changed`.

### 10.3 Plot ranges as shown

Reading a plot's `x_range` / `y_range` returns the range the plot **shows
now**, whatever the zoom mode: with `auto`, `auto_border`,
`spike_insensitive` or `mean_centered`, that is the range kst computed from
the data at the last update, so a client can follow autoscaling (poll on
`ui.changed`). In data coordinates, also on log axes. Setting either still
makes that axis `fixed` (section 8). Read `x_zoom_mode` / `y_zoom_mode` to
know whether the user or kst chose the range.

### 10.4 Temporary objects and `replace`

**`temporary: true`** (`object.create` parameter):

```json
{"method": "object.create",
 "params": {"type": "data_vector", "temporary": true,
            "props": {"data_source": "DS1", "field": "TEMP_BATT", "count_from_end": true, "num_frames": 50}}}
```

- The object belongs to this connection: it is deleted when the connection
  closes (with everything that uses it), and it is **never saved** in a
  `.kst` file.
- **Promote on use:** as soon as a permanent object uses a temporary one
  (a curve the user makes in the GUI from a temporary vector, a permanent
  equation a script makes from it), the temporary object becomes permanent:
  it no longer belongs to the connection, stays after the connection closes,
  and is saved like any other. Objects that only temporary objects use stay
  temporary. Promotion is one way: deleting the permanent user does not make
  the object temporary again. So a saved `.kst` file never refers to an
  object it does not contain, and nothing the user made goes away when a
  script exits.
- Being shown in a plot counts as use: a temporary curve or image added to
  a plot becomes permanent, so nothing the user can see goes away when the
  script exits.
- Data sources cannot be temporary (`invalid_params`): kst has one per file,
  shared by everyone. Neither can view items (plots, labels, ...): they
  are what the user sees and arranges.
  A data source that only temporary objects read is not saved, though:
  the file would otherwise name a data file nothing in it uses.
- Creating, changing or deleting temporary objects does not mark the
  session as modified, so kst does not ask to save a session a script
  only read from.
- Slave primitives (a vector's `max`, a data object's outputs) are
  temporary when their provider is.
- New read-only property of every object: `temporary` (bool).

**`replace: true`** (`object.create` parameter): update an existing object
instead of making another one. Meant for results a script recomputes (a
refit replaces the fit curve), which stay permanent and are saved.

```json
{"method": "object.create",
 "params": {"type": "editable_vector", "replace": true,
            "props": {"name": "lorentz fit", "values": {"$blob": 0, "dtype": "f8", "shape": [500]}}}}
```
→ `{"handle": "V12", "type": "editable_vector", "replaced": true}`

- `props.name` is required. The existing object is the one with the same
  type and descriptive name. If there is one, the given props are set on it
  (`object.set`; props not given keep their values) and its handle is
  returned with `"replaced": true`; curves, images and everything that uses
  it follow (section 8.1). If there is none, the object is created as
  usual (`"replaced": false`).
- Several objects of that type with that name → `invalid_params` listing
  them.
- A create-only property (a view item's `tab`, a data source's `file`) that
  differs from the existing object's → `invalid_params`: delete and create
  instead.
- `replace` with `temporary` → `invalid_params` (a temporary object goes
  when the client goes; there is nothing to replace across runs).

### 10.5 Notifications in kst: `session.notify`

```json
{"method": "session.notify", "params": {"message": "Battery over temperature", "level": "error"}}
```
→ `{}`

All notifications appear in the **status bar** (decided 2026-12-14), never
as dialogs or bars over the plots:

| `level` | in kst |
|---|---|
| `info` (default) | the message in the status bar, plain |
| `warning` | the message on an orange background; logged as a warning |
| `error` | the message on a red background; logged as an error |

- Shown for `timeout_ms` (default 10 000; `0` = until the next
  notification replaces it). A click on it dismisses it. One at a time: a
  new notification replaces the one shown.
- Shown in its own part of the status bar, not as the status bar's
  ordinary message: that one is rewritten constantly (the mouse position
  over a plot), and would wipe a notification at once.
- Phase 3 shows only what clients send. How kst shows its *own* errors and
  warnings (equation errors, for one, never reach the status bar today) is
  a separate project (`ipc_plan.md`, follow-ups), which may reuse this
  part of the status bar.
- Logged ones can be read again in Help → Debug Dialog → Log, and light the
  status bar's log icon like any logged warning or error.
- The client gets `{}` at once; there is no notification back when it is
  shown or goes.
- Headless kst only logs (warnings and errors go to stderr, as any logged
  error does).

### 10.6 The event monitor: `event_monitor`

kst's *Event Monitor* data object (left out in phase 1b) evaluates an
expression on every new sample, at full data rate, and logs the samples
where it is true. kst does the per-sample work; a script polls the
monitor and learns about matches without fetching every sample.

| property | type | access | default | meaning |
|---|---|---|---|---|
| `expression` | string | rw, required | | an equation in kst's syntax, true where non-zero, e.g. `"[TEMP_BATT] > 45"` |
| `description` | string | rw | `""` | text for the log message (the expression if empty) |
| `level` | enum `notice`, `warning`, `error` | rw | `warning` | log level of its messages |
| `log` | bool | rw | `true` | write a message to kst's log when it finds matches |
| `matches` | int | r | | number of matching samples found since it was created; only grows |
| `last_match` | int | r | -1 | sample index of the latest match |
| outputs | | | | vectors `index` (sample numbers) and `triggered` (1 where true, else 0) |

Handle prefix `A` (*new*: kst's event monitors had no short name). A client
reads `matches` on each `data.changed` (or on its own timer) and compares it
with the value it saw last: the difference is the number of new matches,
however long it waited. `triggered` says where. The older e-mail and
ELOG options are not exposed. *(Since kst 3.3 an event monitor evaluates
whether or not it logs, so its outputs and `matches` are always current.)*
Event monitors saved in a session keep their `A` handles.

Conditions over time ("above 15 A for more than 2 s") are left to clients
(pykst's `conditions` helpers read the data by frame and keep their state
between reads), or to a sliding-window vector whose `min` slave scalar is
polled (good when episodes last much longer than the client checks).

### 10.7 `connect(file=...)` (client libraries)

Nothing new on the wire: `hello` and `session.info` already report the
session's `file`. `connect(file="flight.kst")` (pykst) /
`Client::connect_file(...)` (kstrs) makes the path absolute against the
client's working directory, canonicalizes it (symlinks resolved), and
connects to the listed session whose `file`, canonicalized the same way, is
that file. None → `NotRunning` ("no kst session has flight.kst open");
several → an error naming them, unless `most_recent=True`.

### 10.8 Decisions and open questions

- *(settled 2026-12-14)* Values polled, two coarse notifications (10.1);
  temporary objects promote on use (10.4); conditions over time left to
  clients; plot ranges read as shown (10.3).
- *(settled 2026-12-14)* Notifications in the status bar, orange for warnings,
  red for errors (10.5).

## 11. IPC data sources (streams) *(since 0.5)*

Phase 4 of `ipc_plan.md` (use case ii). A **producer** (a simulation, an
acquisition program) streams frames of data over the IPC socket into an
in-memory data source inside kst. Nothing touches the disk. kst shows it as
an ordinary data source named **`IPC:<name>`**, providing vectors,
matrices, scalars and strings like any other: data vectors with "last N
frames", skip and average, data matrices by frame, the data wizard,
equations over its fields, and `.kst` layouts that refer to it.

Rates designed for: kst updating the display at 5–30 Hz, and around 6
fields at 1 kHz from one producer (about 48 KB/s). Much more works; see the
measurements in the phase 4 notes.

### 11.1 Model

- A source has a **name** (1–64 characters from `A–Z a–z 0–9 _ . -`).
  kst may have any number of them; each has at most one producer.
- Data arrives in **frames**, numbered from **0** (the first frame
  received) upwards. The **frame layout** is fixed when the producer
  initializes the source (11.3):
  - **vector fields**, each with a **dtype** (section 9.2; default `f8`)
    and **samples per frame** (`spf`, default 1): frame `f` of a field
    with `spf = 10` is its samples `10f … 10f+9`;
  - **matrix fields**, each with a dtype: exactly **one matrix per frame**.
    Its size may change from frame to frame; its geometry (`x_min`,
    `y_min`, `x_step`, `y_step`) is fixed by the layout.
- Every frame carries **every field**: the producer sends groups of N
  complete frames, never part of one. There is no "hold the last value":
  a matrix field gets a matrix in every frame, like a vector field gets
  its samples.
- A field may have a **quantity** and **units** (e.g. `"Angular rate"`,
  `"deg/s"`), as dirfile and ssdb fields do: kst uses them for axis and
  legend labels (`Angular rate \[deg/s\]`), and they are the field's
  `quantity` and `units` meta strings. A matrix field's `quantity` and
  `units` describe its values (kst's `z_` meta strings, used in the image
  title), and it may also have `x_quantity`, `x_units`, `y_quantity`,
  `y_units` for its axes.
- **Static scalars and strings** are given with the layout (like the
  constants of a dirfile or ssdb) and do not change during a run.
- Every source also has the vector field **`INDEX`**: the frame number
  (`spf` 1, computed, costs no memory). The producer cannot declare a field
  of that name. A vector field named `TIME`, `Time` or `time` is offered as
  a time axis, as for every data source (the producer sends it like any
  other field).
- **Buffer:** a circular buffer keeps the **newest** frames. When it is
  full, the oldest frames are dropped (from all fields together). The frame
  number keeps increasing; dropped frames are no longer readable: a vector
  reads them as **NaN**, a data matrix of a dropped frame reads as one NaN
  pixel. So a "last N frames" vector is unaffected (as long as N frames
  fit), and a vector over a fixed frame range shows a gap instead of
  drifting. Its size is chosen **only by the producer**, at
  initialization, in frames or in bytes (11.3); kst's GUI does not change
  it. Samples are held in the field's dtype (an `i2` field costs 2 bytes a
  sample) and converted to doubles when read.
- **A source is like a data file on disk**, owned by its producer, who
  creates and fills it. It lives in the kst process, not in a session.
  The session's `IPC:<name>` data source only reads it, like a data source
  reads a file: deleting the data source, or replacing the session, does
  nothing to the source or to the producer's connection, and a new
  `IPC:<name>` data source sees everything buffered. The only question is
  when the "file" is deleted (11.2).

### 11.2 Lifetime

| event | what happens |
|---|---|
| `stream.open` of a name that does not exist | the source is made, with its layout and no frames: run 1 |
| `stream.open` of an existing source with no producer, or by its own producer | **re-initialization**: all frames are dropped, the frame number starts again at 0, `run` grows by 1, and the layout, static scalars and strings and buffer size are replaced. Readers see a file that was truncated: vectors start over (kst's usual handling) |
| `stream.open` while another connection is its producer | `in_use` (data: `producer`, that connection's `client_id`). Another client can of course open a source of another name |
| `stream.close`, or the producer's connection closes | the source has **no producer**. Its data **stays**, and is shown as before |
| its data source is deleted (data manager, `object.delete`), or the session is replaced (*File → New*, *File → Open*, `session.clear`, `session.open`) | **while a producer is connected:** nothing happens to the source: its data, frame numbers and producer stay, and a data source for it made later (from a loaded file, the data wizard, a script) shows everything buffered. **With no producer:** see the next row |
| **no producer and no data source refers to it** | the source is **deleted** and its memory freed. kst checks when the producer goes, when a data source is deleted, and when a session has finished loading (not in between), so opening a session that refers to the source keeps it, even after its producer has gone |
| `stream.delete {name}` (11.6) | the source is deleted at once, whoever refers to it |
| kst exits | all sources are gone |

**A re-initialization with a different layout** (the only way a layout
changes; a run cannot change it):

| change | the session's vectors, matrices, scalars, strings |
|---|---|
| field kept (same or different `spf` or dtype) | start over at frame 0 like any field (a truncated file), at the new `spf` |
| field removed (or renamed: kst cannot tell, it is a removal and an addition) | keep their field name and show no data, like a missing field of a dirfile or ssdb source; not deleted; filled again by a later run that has the field |
| field added | offered for new vectors (data wizard, `fields`) |
| static scalar or string changed / added / removed | new value / appears / keeps its name and reads NaN or `""` |
| matrix geometry changed | at the next update |

**A session that refers to an unknown source** (a `.kst` file with
`IPC:sim1`, opened before any producer has initialized `sim1`) loads
anyway, as with an ssdb source whose server is not there yet: its data
source, vectors, matrices and plots exist, with no data. When a producer
initializes `sim1`, they fill in. (Use case ii: a layout designed in the GUI
is a template for every run.)

### 11.3 `stream.open`: initialization

```json
{"method": "stream.open",
 "params": {"name": "sim1",
            "buffer": {"bytes": 2147483648},
            "fields": [{"name": "t", "quantity": "Time", "units": "s"},
                       {"name": "x", "spf": 10, "dtype": "f4",
                        "quantity": "Position", "units": "m"},
                       {"name": "counts", "dtype": "u2"},
                       {"name": "camera", "matrix": true, "dtype": "u2",
                        "x_step": 0.1, "y_step": 0.1, "quantity": "Intensity", "units": "counts",
                        "x_quantity": "x", "x_units": "mm", "y_quantity": "y", "y_units": "mm"}],
            "scalars": {"gain": 2.5, "run_number": 17},
            "strings": {"config": "fast", "site": "lab 2"}}}
```
→
```json
{"name": "sim1", "run": 3, "data_source": "DS2",
 "buffer": {"frames": 1747626, "bytes": 2147483648}}
```

| param | type | default | meaning |
|---|---|---|---|
| `name` | string | required | the source is `IPC:<name>` |
| `fields` | list | required, at least one | the frame layout, in this order. Each `{"name", "dtype"?, "spf"?, "quantity"?, "units"?}` for a vector field, or `{"name", "matrix": true, "dtype"?, "x_min"?, "y_min"?, "x_step"?, "y_step"?, "quantity"?, "units"?, "x_quantity"?, "x_units"?, "y_quantity"?, "y_units"?}` for a matrix field (geometry default 0, 0, 1, 1; quantity and units default empty); a bare string is a vector field with defaults. Names unique among all fields, scalars and strings; not `INDEX` |
| `buffer` | object | `{"bytes": <default>}` | `{"frames": N}` keeps the newest N frames; `{"bytes": N}` keeps the newest frames that fit in N bytes of samples. Default: 1 GiB, or a quarter of the machine's RAM if that is smaller. At least one frame is always kept |
| `scalars` | object | `{}` | static scalars: name → number |
| `strings` | object | `{}` | static strings: name → string |

- Makes this connection the producer and (re)initializes the source
  (11.2).
- Makes sure the session has the `IPC:<name>` data source (creating it if
  needed) and returns its handle in `data_source`, so a client can build
  vectors on it at once. The fields exist from now on, with 0 frames.
- The result's `buffer` gives the size as given and, when it can be
  worked out, the other one: without matrix fields every frame has the
  same size, so frames and bytes convert; with matrix fields (whose size
  varies) the other one is `null`.
- `writes: true` (it changes the session).

### 11.4 `stream.append`: streaming

```json
{"method": "stream.append",
 "params": {"name": "sim1", "frames": 33,
            "data": {"t":      {"$blob": 0, "dtype": "f8", "shape": [33]},
                     "x":      {"$blob": 1, "dtype": "f4", "shape": [330]},
                     "counts": {"$blob": 2, "dtype": "u2", "shape": [33]},
                     "camera": {"$blob": 3, "dtype": "u2", "shape": [33, 480, 640]}}}}
```
→ `{"frame_count": 4128}`

| param | type | meaning |
|---|---|---|
| `name` | string | a source this connection is the producer of; otherwise `invalid_params` (hint: `stream.open` first, or another connection is its producer) |
| `frames` | int ≥ 1 | N, the number of complete frames in this group |
| `data` | object | **every** field of the layout → its data for the N frames (a missing or unknown field → `invalid_params`). A vector field: an `array` of shape `[N × spf]` in the field's dtype. A matrix field: either one `array` of shape `[N, height, width]` (all N matrices the same size), or a list of N 2-d `array`s (sizes may differ), each in the field's dtype |

- Arrays must have the field's dtype exactly (`invalid_params` otherwise;
  a client converts before sending). Plain JSON numbers (section 9.3) are
  accepted too and converted.
- Appends the N frames. The result is the frame number after the last
  frame received (`frame_count`), counting dropped frames too.
- Nothing is appended if any part is invalid. A group bigger than the
  buffer keeps only its newest frames.

**Where it runs: a threaded receiver.** Appends never need the GUI thread.
When none of this connection's earlier requests is still waiting for or
running on the GUI thread, kst's IPC I/O thread stores the frames at once,
under the data source's own lock, so data keeps flowing while the GUI is
busy (a long file open, a dialog: appends are not held by the execution
gate, section 6.3), and while kst is paused. Otherwise an append waits its
turn behind those requests, so a connection's requests still take effect
in the order sent. In particular a producer may send `stream.open` and its first
appends without waiting for the answer: the appends wait behind the open
(which runs on the GUI thread) and go into the new run; if the open fails,
they fail too (`invalid_params`: not the producer). There is no thread to
start per source: the receiver is kst's IPC I/O thread. The ring buffer
grows as data arrives, up to its size, rather than being allocated at
`stream.open`.

The receiver writes straight into the ring buffer and advances the frame
count as soon as a group has arrived, whatever the GUI thread is doing,
like a data file growing on disk. kst reads it like one: each update
cycle takes the frame count once, at its start, so every reader in one
cycle sees the same frames, and asks for updates as for any data source
with new data, so plots follow at kst's update rate (`update_period_ms`)
however fast appends come. The receiver and readers share a short lock
(one copy per read or append). One difference from a file: a full buffer
drops its oldest frames while a cycle may be reading them, so in that
cycle a reader at the very oldest edge (a "last N" vector with N close to
the buffer's size) may get NaN for a frame another field still read; the
next update corrects it.

**Pipelining.** A producer need not wait for each answer before sending the
next group; the client libraries keep several in flight and report an
error from an earlier append at the next call (11.7).

### 11.5 Flow control

- **Data is never dropped for being too fast**, only by the ring buffer,
  oldest first. The receiving thread reads each connection as fast as it
  can and copies into the ring buffer; nothing waits for the GUI thread.
  The only other buffer is the **OS socket buffer** (the kernel's; about
  200 KB for a Unix socket on Linux), which smooths short bursts: if the
  producer writes faster than kst can receive, it fills and the
  producer's `write()` **blocks** until kst catches up. kst's memory is
  bounded by the ring buffer.
- An append is read and stored whole, up to the protocol's limit for one
  frame (`max_frame_length`, 1 GiB, section 2; bigger is a framing error).
  The client libraries split large groups into appends of at most 16 MiB
  (11.8), which avoids holding a big frame in memory twice.
- **Pausing kst, or a busy GUI, never blocks the producer:** frames are
  stored (and old ones dropped) meanwhile; plots catch up at the next
  update.
- A producer must read kst's answers: unread answers count towards the
  256 MiB output limit (section 6.5). The client libraries do this.

### 11.6 `stream.close`, `stream.delete`, `stream.list`

- `stream.close {name}` → `{}`: this connection stops being the producer
  (as if it had disconnected; 11.2). Not an error if it was not.
- `stream.delete {name}` → `{}`: deletes the source and frees its memory
  now (any client may). Data sources that refer to it then have no data,
  like a session's data source of a source nobody has opened yet (11.2);
  its producer, if any, is no longer one (its next `stream.append` fails
  with `invalid_params`). Unknown name → `invalid_params`. `writes: true`.
- `stream.list` → `{"streams": [{"name": "sim1", "run": 3, "producer": true,
  "frame_count": 4128, "first_frame": 0, "data_source": "DS2"}, ...]}`.
  `data_source` is `null` if the session has none for it. A read.

### 11.7 The `ipc_source` type

A data source whose file is `IPC:<name>` has the type **`ipc_source`**
(named so it does not clash with the client libraries' `Stream` producer
objects; inherits `data_source`, handle prefix `DS`). `object.create` of a
`data_source` with `file: "IPC:<name>"` gives the session's data source of
that source, making it if needed, whether or not the source exists yet
(11.2). `object.delete` deletes the session's data source, not the source.
All properties are read-only; nothing about a source is set except by its
producer.

| property | type | meaning |
|---|---|---|
| `stream_name` | string | `<name>` |
| `initialized` | bool | a producer has initialized it (false for a source a session refers to that no producer has made yet, 11.2) |
| `producer` | bool | a producer is connected |
| `run` | int | grows at each initialization |
| `frame_count` | int | (from `data_source`) frames received, as visible at the last update |
| `first_frame` | int | oldest frame held; earlier ones read as NaN |
| `buffer` | object | `{"frames": n, "bytes": null}` or `{"frames": null, "bytes": n}`, as given (11.3) |
| `buffer_used` | int | bytes held now |

The data source has no configuration dialog.

**Live updates (section 10):** new frames make kst update, so watching
clients get `data.changed` at kst's update rate, and `data_vector.read`
(10.2) returns the new frames by absolute frame number (dropped frames as
NaN). A re-initialization looks like a truncated file: `frame_end` goes
down; clients watch `run` (or `frame_end` going down) to start over. A
producer connecting or leaving, and a re-initialization, also cause
`data.changed`.

### 11.8 Client libraries

Not wire protocol; both libraries offer the same. A stream uses **its own
connection** to the same kst socket, opened by the library, so it does not
tie up the client's connection for control calls, and back-pressure on the
stream never delays them.

```rust
let mut k = kstrs::Client::connect_or_start(Some("sim"), Default::default())?;
let mut s = k.stream("sim1")
    .field("t").units("Time", "s")
    .field_spf("x", 10, Dtype::F4).units("Position", "m").matrix("camera", Dtype::U2)
    .scalar("gain", 2.5).string("config", "fast")
    .buffer_frames(1_000_000)
    .open()?;
k.open_session("sim_layout.kst")?;          // a layout that refers to IPC:sim1
loop {
    step(&mut t, &mut x, &mut img);
    s.push(n).values("t", &t).values("x", &x).matrix("camera", &img, 480, 640).send()?;
}
s.close()?;                                  // or drop it: the data stays in kst
```

```python
s = k.stream("sim1", fields=[pykst.field("t", quantity="Time", units="s"),
                              pykst.field("x", spf=10, dtype="f4", units="m")],
             scalars={"gain": 2.5}, buffer_frames=1_000_000)
s.append(t=t, x=x)                           # NumPy arrays: N frames of every field
s.close()
```

- `send()` / `append()` do not wait for the answer: up to 8 appends are in
  flight; an error from one is returned by a later call or by `flush()`,
  which waits for all answers. They convert to the field's dtype.
- Dropping (Rust) or closing the stream closes its connection; the data
  stays in kst.
- A group of more than 16 MiB is sent as several appends of whole frames
  (frames carry no numbers, so this changes nothing for kst).

### 11.9 Decisions and open questions

- *(decided 2026-12-15, by the user)* Name `IPC:<name>`; complete frames
  only, every field in every frame (matrices too, no hold); typed fields
  with optional quantity and units;
  static scalars and strings; buffer size set only by the producer, in
  frames or bytes; no configuration dialog; no `frame_rate` (the producer
  sends its own time field); an unknown source in a loaded session waits
  like ssdb; re-initialization resets; one producer per source; data
  stays after disconnect; flow control blocks, never drops; a threaded
  receiver, so pausing or a busy GUI never blocks the producer; a stream
  uses its own connection to the same socket.
- *(decided 2026-12-15, by the user)* A source is like a data file on
  disk, owned by its producer; kst's data source only reads it. Deleting
  the data source or replacing the session leaves it alone. It is deleted
  when it has neither a producer nor a data source referring to it,
  checked after a session load finishes (so a session that refers to it
  keeps it), or by `stream.delete`.

## 12. Interaction *(since 0.6)*

Phase 5 of `ipc_plan.md` (use cases iii and v). The display drives the
client: entries a client adds to kst's menus and toolbar (12.1), clicks and
zooms in plots (12.2), and programs a `.kst` file starts with the session
(12.4). Reading a curve's data within a range (12.3) lets a script work on
the part of a curve the user is looking at.

Unlike `data.changed` and `ui.changed` (section 10), which only say "look
again", the events of this section **are** the information: a choice from a
menu or a click happens once and cannot be read back later by polling. So
they are queued, not merged (12.5), except range changes, where only the
latest range matters.

### 12.1 Client-registered actions

A client adds entries to kst's plot context menu, to a toolbar or to a
menu. Choosing one sends the client an `action.triggered` event.

```json
{"method": "action.add",
 "params": {"id": "fit", "text": "Fit Lorentzian", "where": "curve"}}
```
→ `{}`

| param | type | default | meaning |
|---|---|---|---|
| `id` | string | required | chosen by the client; 1–64 characters; unique among this connection's actions. Adding an `id` the connection already has replaces that action (text, place, state) |
| `text` | string | required | the entry's text, as shown. `&` marks a keyboard accelerator in menus, as in Qt (`&&` for a literal `&`) |
| `where` | enum | `"plot"` | `plot`, `curve`, `image`: the context menu of a plot (12.1.1); `toolbar`: the *Scripts* toolbar; `menu`: the *Scripts* menu (12.1.2) |
| `tooltip` | string | `""` | shown when hovering over the entry; for toolbar entries, also in the status bar |
| `checkable` | bool | `false` | the entry has an on/off state, toggled when chosen |
| `checked` | bool | `false` | its state, if `checkable` |
| `enabled` | bool | `true` | a disabled entry is shown greyed out and cannot be chosen |
| `icon` | string or `array` | none | an icon: the name of an icon of the desktop's icon theme (freedesktop names, e.g. `"media-playback-start"`), or the bytes of an image file in any format kst can read (PNG, SVG, JPEG, ...: an `array` of dtype `u1`, section 9, at most 1 MiB). A theme name the desktop does not have, or bytes kst cannot read, give no icon (logged as a warning), not an error |

- `action.set {id, text?, tooltip?, checked?, enabled?, icon?}` (`icon: null`
  removes it) → `{}` changes an
  action of this connection (`where` cannot change: add it again).
  Setting `checked` sends no event.
- `action.remove {id}` → `{}` removes it. Unknown `id` → `invalid_params`.
- `action.list` → `{"actions": [{"id", "text", "where", "tooltip",
  "checkable", "checked", "enabled", "icon"}, ...]}` (`icon`: the theme
  name, `true` for an image, or `null`): this connection's actions,
  in the order they were added.
- Actions belong to the **connection**: they vanish when it closes, are
  never saved in a `.kst` file, and are not touched when the session is
  replaced (`session.open`, *File → Open*): a script's menu entries stay
  while it runs. Other connections cannot see or change them.
- All four methods are reads for the execution gate (section 6.3): they
  change no kst object, and are not held back by a modal dialog.

#### 12.1.1 Context menus: `plot`, `curve`, `image`

Right-clicking a plot (in its data area or on its axes) opens kst's context
menu. Client actions come right after the menu's title, before kst's own
entries, grouped by client in the order the clients connected, with a
separator after each client's group. The menu shows the actions as they are
when it opens.

- `plot`: always shown.
- `curve`: shown when the plot has at least one curve. If a curve is
  **under the cursor** (the nearest curve, if it passes within 8 pixels of
  the point where the menu was opened; kst's double-click uses the same
  rule to choose which curve to edit), the entry acts on that curve. If
  not, the entry is a submenu listing the plot's curves by name, as kst's
  own *Fit* and *Filter* entries do, and the choice says which.
- `image`: the same for images: under the cursor means the point is inside
  the image's area; otherwise a submenu of the plot's images.

The event:

```json
{"jsonrpc": "2.0", "method": "action.triggered",
 "params": {"id": "fit", "generation": 4, "tab": 0, "plot": "P2",
            "curve": "C3", "image": null,
            "x_range": [12.5, 18.0], "y_range": [-0.2, 1.4],
            "point": [15.1, 0.93], "checked": null}}
```

| member | meaning |
|---|---|
| `id` | the action's `id` |
| `generation` | the session generation (section 10.1) the handles belong to |
| `tab` | index of the plot's tab |
| `plot` | the plot whose menu it was |
| `curve` | `where: "curve"`: the curve chosen (under the cursor, or from the submenu); otherwise the curve under the cursor, or `null` |
| `image` | `where: "image"`: the image chosen; otherwise the image under the cursor, or `null` |
| `x_range`, `y_range` | the plot's ranges **as shown** when the menu opened (section 10.3), in data coordinates. Until kst has an x-range selection tool (`ipc_plan.md`, deferred), "the region the user means" is the visible region: zoom to it, then right-click |
| `point` | where the menu was opened, in data coordinates, or `null` if outside the data area (on an axis) |
| `checked` | the new state of a `checkable` action, else `null` |

A plot in a shared axis box is reported as itself, with its own ranges.
Curves and images are kst *relations*; a client that wants the plot's other
curves reads the plot's `relations` property.

#### 12.1.2 Toolbar and menu: `toolbar`, `menu`

- `toolbar` actions go into a toolbar called *Scripts*, which kst shows
  when its first action is added and hides when its last one is removed.
  An entry with an icon shows the icon, with its text as tooltip (like
  kst's own toolbar buttons); one without shows its text. Grouped by client
  like the context menu. The user may move the toolbar like kst's others; its position is
  remembered, its contents are not.
- `menu` actions go into a *Scripts* menu in the menu bar, before
  *Settings*, shown only while it has entries; grouped by client the same
  way.
- Menu entries (here and in context menus) show the icon, if any, beside
  the text.
- In both, the tooltip of each group's entries ends with the client's name
  (from `hello`), so the user can tell which program an entry belongs to.

The event has `id`, `generation`, `tab` (the current tab), `checked`, and
`plot`: the plot the mouse is over when the action is chosen from a menu or
by a shortcut, else the plot most recently clicked or zoomed on the current
tab, else `null`. No `curve`, `image`, ranges or `point`.

Keyboard shortcuts for client actions are left out of 0.6 (they would
compete with kst's own); a later version may add them.

### 12.2 View events: clicks and zooms

Turned on, like the notifications of section 10, by `session.watch`
(new flags, each off when a client connects):

```json
{"method": "session.watch", "params": {"clicks": true, "ranges": true}}
```

#### 12.2.1 `view.clicked`

A left-button click in a plot's data area, in kst's normal (data) mode: the
button is pressed and released with the mouse moving less than 4 pixels in
between, so it is not a zoom drag. kst does what it always does with such a
click (nothing); the event is in addition. Double-clicks (which open an edit
dialog) send `view.clicked` for their first click only.

```json
{"jsonrpc": "2.0", "method": "view.clicked",
 "params": {"generation": 4, "tab": 0, "plot": "P2",
            "point": [15.1, 0.93], "pixel": [212, 87],
            "modifiers": ["shift"],
            "curve": "C3",
            "image": {"handle": "I1", "matrix": "M1", "index": [41, 17], "value": 812.0}}}
```

| member | meaning |
|---|---|
| `plot`, `tab`, `generation` | as in 12.1.1 |
| `point` | the click in data coordinates |
| `pixel` | the click in pixels from the top left of the plot's data area (x right, y down) |
| `modifiers` | the keys held: any of `"shift"`, `"ctrl"`, `"alt"`, `"meta"` (Ctrl- and Shift-drag zoom, but a click without a drag does not) |
| `curve` | the curve under the cursor (12.1.1), or `null` |
| `image` | the image under the cursor, or `null`: its `handle`, its `matrix`, the matrix element clicked `index: [x, y]` (column, row; row 0 at the matrix's `y_min`, as in section 8.1) and that element's `value` |

#### 12.2.2 `view.range_changed`

```json
{"jsonrpc": "2.0", "method": "view.range_changed",
 "params": {"generation": 4,
            "plots": [{"plot": "P2", "tab": 0, "x_range": [12.5, 18.0], "y_range": [-0.2, 1.4],
                       "x_zoom_mode": "fixed", "y_zoom_mode": "auto"}]}}
```

- Sent when a plot's range changes because **someone zoomed**: the user
  (mouse, keyboard, wheel, the *Zoom* menus, undo of a zoom), a script
  (`x_range`, `x_zoom_mode`, `auto_zoom`, ...), or a plot tied to or sharing
  an axis with one that was zoomed. Precisely: an axis whose zoom mode
  changed, or whose mode is `fixed` and whose range changed. An axis that
  autoscales and follows new data does **not** cause the event (that would
  be every update while data streams in); `ui.changed` (section 10.1) and
  polling `x_range` cover that.
- Each entry gives the plot's ranges as shown afterwards (10.3), both axes,
  whichever changed.
- **Coalesced, latest wins:** kst sends at most one `view.range_changed`
  per 100 ms per connection; it lists every plot whose range changed since
  the last one, each once, with its latest ranges. A drag zoom in kst
  changes the range once, at the release; keyboard or wheel zooming in
  quick succession arrives as one event with the final ranges.
- Log mode changes count as range changes (the range shown is in data
  coordinates either way).

### 12.3 Data within a range: `curve.data`

New method of `curve` (`writes: false`):

```json
{"method": "object.call",
 "params": {"handle": "C3", "method": "data", "args": {"x_range": [12.5, 18.0]}}}
```
→
```json
{"value": {"x": {"$blob": 0, "dtype": "f8", "shape": [1374]},
           "y": {"$blob": 1, "dtype": "f8", "shape": [1374]},
           "index": {"$blob": 2, "dtype": "i8", "shape": [1374]}}}
```

| arg | type | default | meaning |
|---|---|---|---|
| `x_range` | range | all | keep the samples with `x_min ≤ x ≤ x_max` |
| `y_range` | range | all | keep the samples with `y_min ≤ y ≤ y_max` |
| `errors` | bool | `false` | also return the curve's error vectors that it has, as `x_error`, `y_error`, `x_minus_error`, `y_minus_error` |

- Returns the curve's samples (x and y as kst draws them: when x and y
  have different lengths, kst interpolates the shorter to the longer one's
  length) that lie inside the ranges given, in their original order, with
  `index`, each sample's position in that sequence. Samples where x or y is NaN are left
  out when a range is given on that axis.
- `x_range` and `y_range` together keep the samples inside the rectangle,
  so `args: {"x_range": ev.x_range, "y_range": ev.y_range}` gives the
  points visible in the plot (on log axes too: ranges are in data
  coordinates).
- Without either range, everything (a copy of the curve's data).
- Done in kst so that only the selected samples cross the socket.

### 12.4 Session scripts

A `.kst` file may name **programs to run with the session**: an alert
script (use case iii), a control panel, a data producer. Any language: kst
runs a command, not a Python file. They are called *scripts* in kst's GUI
(*File → Session Scripts…*).

#### 12.4.1 Declaring them

In the `.kst` file:

```xml
<scripts>
  <script command="python3 alert.py --limit 45" restart="on_crash"/>
  <script command="venv/bin/python panel.py"/>
  <script command="./target/release/producer"/>
</scripts>
```

Over IPC, the session property `scripts` (`session.get` / `session.set`;
also in `describe`'s pseudo-type `session`):

```json
{"method": "session.set",
 "params": {"props": {"scripts": [{"command": "python3 alert.py --limit 45", "restart": "on_crash"}]}}}
```

| member | type | default | meaning |
|---|---|---|---|
| `command` | string | required | the program and its arguments (12.4.2) |
| `restart` | enum | `"never"` | `never`, or `on_crash`: start it again if it exits with a non-zero status or is killed by a signal kst did not send |

- Setting `scripts` replaces the list and marks the session modified; it
  starts nothing, and stops only scripts that were removed from the list
  (a changed command counts as removed and added). The list is run when a
  session is loaded (12.4.3). *File → Session Scripts…* has *Run Once*,
  *Run and Trust* and *Stop* buttons for trying them out.
- `session.scripts` → `{"scripts": [{"command", "restart", "state",
  "pid", "exit_code", "restarts", "trusted", "error"}, ...]}` reports each
  entry: `state` is one of
  `not_started`, `waiting_for_trust` (the prompt is showing),
  `not_trusted` (the user said no), `disabled` (non-interactive mode
  without the opt-in, 12.4.5), `running`, `restarting` (waiting to start
  again after a crash), `stopped` (by kst or the user), `exited` (it ended
  by itself, or could not start: `exit_code` is its status, `null` if a
  signal killed it; `error` says why it could not start), `crashed` (kst
  gave up restarting it). `pid` is set while it runs; `restarts` counts
  restarts after crashes; `trusted` says whether the user trusts the
  command in this folder (12.4.4). A read.

#### 12.4.2 The command

- Split into words like a shell would split it (quotes `'` `"` and `\`
  escapes), but **no shell** runs it: no variables, globs, pipes or `;`.
  For those, name the shell: `sh -c '...'`.
- The **working directory** is the **canonical** folder of the `.kst` file
  (symlinks resolved when the session is loaded; the session must have been
  saved: an unsaved session's scripts are not run). If it cannot be
  resolved, the scripts are not run and kst says why: symlink tricks fail
  early rather than run somewhere unexpected.
- The first word is the program. With a `/` in it, it is a path, relative
  ones resolved against that folder (`./producer`, `venv/bin/python`); without
  one, it is looked up in `$PATH` (`python3`, `cargo`).
- **kst never chooses an interpreter** (no guessing from `.py` or other
  file extensions; decided 2026-12-15): it is named in the command
  (`python3 alert.py`, `venv/bin/python alert.py`, `sh run.sh`), or comes
  from the program's own `#!` line (`./alert.py`), exactly as when the
  command is typed in a terminal. Compiled programs (`./producer`) run
  directly. kst does not activate environments.
- **No variables:** `$HOME`, `${X}`, `~` and the like are not expanded;
  they are passed on as written.
- Arguments are passed as they are; relative file names in them work
  because of the working directory.
- **Environment:** kst's own, plus `KST_SESSION` (the session's socket, so
  `connect()` in pykst and kstrs finds this kst, section 1.1) and
  `KST_SESSION_FILE` (the `.kst` file's absolute path).

#### 12.4.3 When they run, and trust

A `.kst` file from someone else must not run code silently (`ipc_plan.md`,
"Security"). When a session has finished loading (from the GUI, the
command line or `session.open`):

1. Scripts the user **trusts** (12.4.4) start at once.
2. For the others, kst shows **one** dialog listing each command exactly as
   written, with its working directory (the `.kst` file's folder), and
   three buttons that apply to all the commands listed:

   | button | what happens |
   |---|---|
   | *Run Once* | start them now; ask again the next time a session with them is opened. Restarts after a crash (12.4.6) still happen while this session is open |
   | *Run and Trust* | start them now, and trust them from now on (12.4.4) |
   | *Don't Run* (the default button, also Escape and closing the dialog) | do not start them; ask again the next time |

   The dialog is not modal and does not hold up loading or scripting (no
   nested event loop); the scripts start when the user answers. If the
   session is replaced first, the dialog goes. To answer differently for
   different commands, choose *Don't Run* and use *File → Session
   Scripts…*, which has the same three choices per script.
3. A session loaded with no file (a new session) runs nothing.

The user can see, start, stop and forget the trust of the session's scripts
in *File → Session Scripts…*, which also shows each one's state and the
last lines of its output.

#### 12.4.4 The trust key

*(decided 2026-12-15, by the user)* Trust is a grant: "run this command
with this working directory". It is recorded per user, in kst's settings,
as the pair

- the **canonical path of the `.kst` file's folder** (symlinks resolved),
  which is the script's working directory, and
- the **command**, compared word for word after splitting it into words
  (12.4.2), so extra spaces or different quoting of the same words do not
  matter.

A grant applies to every `.kst` file in that folder that has that command.
The same command from another folder (another `alert.py`), a `.kst` file in
a subfolder, a moved or copied session, or any change to the command (an
argument too) is a different pair and asks again. Settings that do not
change what runs (`restart`) are not part of it.

What a trusted command does is not checked: if the files it runs or reads
change, it runs the new ones, like any script one runs on one's own
computer. This is deliberate (decided with the user): hashing the files
a command names would protect only the top-level script, not the modules,
libraries or programs it uses, and would ask again at every edit or
rebuild. The protection that matters, that a `.kst` file from someone
else never runs anything without being asked, comes from the folder being
part of the grant.

Grants are listed, and can be revoked, in *File → Session Scripts…*.

#### 12.4.5 Headless and non-interactive kst

In non-interactive mode (`--headless`, command-line export, no display),
nobody can answer the trust dialog, so **no script runs** unless kst was
started with **`--run-session-scripts`** (decided 2026-12-15). That
option means *Run Once* for every session kst loads while it runs: the
scripts start without asking, trusted or not, and no grant is recorded.
It works the same in an interactive kst (no dialog is shown).
pykst and kstrs offer it as `start(..., run_session_scripts=True)`.
Without it, a non-interactive kst sets each script's state to `disabled`
and logs that it did not run them.

#### 12.4.6 Lifetime and output

- **Process group:** each script runs in a process group of its own
  (`setpgid(0, 0)` in the child before it starts), and kst signals the
  whole group, so programs a shell or wrapper started (`sh -c 'a; b'`, a
  wrapper without `exec`) stop with it. A process that leaves the group
  itself (`setsid`, daemonizing) is not signalled. A side effect: a Ctrl-C
  in the terminal kst was started from does not reach the scripts; kst
  stops them as below.
- **Stopping:** when the session closes (*File → New*, opening another
  `.kst`, `session.clear`, `session.open`, *Stop* in the dialog) or kst
  quits, kst sends each running script's process group **SIGTERM**, and
  SIGKILL to the group if the script is still running 3 s later (on quit,
  kst waits for them, at most those 3 s). Reopening the same file stops
  the scripts and starts them again.
- **If kst dies** (crash, SIGKILL), Linux sends the script SIGTERM
  (`PR_SET_PDEATHSIG`). That reaches only the program kst started, not
  programs *it* started, which may be left running: wrappers should end
  with `exec` (`exec venv/bin/python alert.py`) so the program replaces
  the shell. (A supervisor process or a cgroup per script would close
  this gap; not in 0.6.)
- **Restart** (`restart: "on_crash"`): after an exit with a non-zero
  status, or death by a signal kst did not send, kst starts it again after
  1 s, then 2, 4, … up to 60 s between tries. After 5 crashes within
  10 minutes it gives up: state `crashed`, an error in the log and in the
  status bar. An exit with status 0 is "done": not restarted, logged as a
  notice.
- **Output:** each line a script writes to stdout or stderr goes to kst's
  log (*Help → Debug Dialog → Log*) as a notice, prefixed with the
  program's name (`alert.py: temperature normal`). A script that exits
  with a non-zero status, or is killed, is logged as an error (warning
  if it will be restarted) and shown in the status bar like a
  `session.notify` error. Scripts that want to tell the user something
  use `session.notify` (section 10.5).
- A script's stdin is closed (`/dev/null`).

### 12.5 Event delivery

- `action.triggered` and `view.clicked` are **queued** per connection, in
  the order they happened, and never merged. kst keeps at most 1000 unsent
  ones per connection; beyond that it drops the oldest, and the next event
  sent has `"dropped": n`. (A client stops reading only when it is stuck;
  the limit keeps that from costing kst memory.)
- `view.range_changed` is merged as described in 12.2.2.
- They are written to the connection as they happen, like the
  notifications of section 10, also while the client waits for a response
  of its own.
- A client that never added an action and never turned `clicks` or
  `ranges` on receives none of them.

### 12.6 Client libraries

Not wire protocol.

**pykst** (callbacks run on pykst's dispatcher thread, one at a time, like
the `@k.on(...)` callbacks of phase 3; `k.run_forever()` runs until the
connection closes or Ctrl-C):

```python
k = pykst.connect()

@k.action("Fit Lorentzian", where="curve")
def fit(ev):                            # ev.plot, ev.curve (objects), ev.x_range, ev.y_range, ev.point
    d = ev.curve.data(x_range=ev.x_range)          # dict of NumPy arrays: x, y, index
    params, model = lorentz_fit(d["x"], d["y"])
    xv = k.editable_vector(d["x"], name="lorentz x", replace=True)
    yv = k.editable_vector(model, name="lorentz fit", replace=True)
    c = k.curve(x=xv, y=yv, color="black", name="lorentz curve", replace=True)
    if c not in ev.plot.relations:                 # on a refit it is already there
        ev.plot.add(object=c)

run = k.action("Start run", where="toolbar", checkable=True,   # without a function: an Action
               icon="media-playback-start")                # or icon=pathlib.Path("start.png"), or bytes
@run.triggered
def toggle(ev):
    start() if ev.checked else stop()
run.enabled = False                                # action.set

@k.on("click")
def clicked(ev): print(ev.plot, ev.point, ev.curve, ev.image)

@k.on("range")
def zoomed(ev):                                    # one call per plot in the event
    print(ev.plot, ev.x_range)

k.run_forever()
```

- The event classes are `ActionEvent`, `ClickEvent` and `RangeEvent`; their
  handles are turned into pykst objects. An event from an older generation
  (the session was replaced since) has `stale = True` and its objects are
  `None`.
- Iterator style too: `w = k.watch(clicks=True, ranges=True, actions=True)`;
  `for ev in w:`. Unlike `data`/`ui` events, click and action events are
  queued, never merged; a watcher merges pending range events per plot.
- `ev.kind` is `"action"`, `"click"` or `"range"`. `ActionEvent.action` is
  the `Action` (its `checked` follows the user's clicks). `k.action()`
  makes an id from the text unless given `id=`.
- `k.action(...)` used without a function, or `Action.remove()`, as above.
- `k.session_scripts()` (the `session.scripts` result) and the `scripts`
  session property.

**kstrs** (blocking, as in phase 3: no reader thread, so no callbacks):

```rust
k.add_action("fit", "Fit Lorentzian", Where::Curve)?;      // add_action_with: ActionOptions
k.watch_view(true, true)?;                                  // clicks, ranges
loop {
    match k.next_event(None)? {     // Some(ViewEvent::Action / Click / Range / Notification)
        Some(ViewEvent::Action(a)) if a.id == "fit" => {
            let d = k.curve_data(a.curve.as_deref().unwrap(), a.x_range, None, false)?;
            ...
        }
        _ => {}
    }
}
```

`next_event` / `poll_events` also return the data/ui notifications of
phase 3 (merged as before). `next_notification` / `poll_notifications`
keep working and return only those, leaving the other events queued for
`next_event` (the existing `Notification` type cannot carry them). Range
events come one per plot. `set_action_icon` sets an `Icon::Theme` or
`Icon::Image`; `set_client_name` overrides the default name.

### 12.7 Decisions and open questions

- *(decided 2026-12-15)* No x-range selection tool in this phase;
  context-action events carry the plot's visible ranges.
- *(decided 2026-12-15, by the user)* Session scripts are commands with
  arguments. Trust is a grant for a (folder, command) pair (12.4.4), with
  no file hashes; the trust dialog offers *Run Once*, *Run and Trust* and
  *Don't Run* (12.4.3). Relative paths are resolved against the `.kst`
  file's folder, which is the working directory; a command names its
  interpreter by path or from `$PATH` (12.4.2).
- *(decided 2026-12-15, by the user)* The working directory is the
  canonical folder of the `.kst` file; the interpreter is named in
  the command or comes from the program's `#!` line, never guessed by kst;
  no variables are expanded.
  `--run-session-scripts` means *Run Once* without asking, in headless and
  interactive kst alike. pykst: `@k.action(...)`, `Action` objects,
  `@k.on("click")`, `@k.on("range")`, `run_forever()`. Client actions at
  the top of the context menu; one shared *Scripts* toolbar and menu;
  optional icons (theme name or image bytes). `view.range_changed` only
  for zooms (user events; autoscaling is state, polled as in section 10).
  One `where` parameter. Bare program names are looked up in kst's
  `$PATH`. Each script runs in its own process group, which kst signals
  as a whole (suggested in a review by another model). Client libraries
  default `client.name` to the program's name (5.1).

## 13. Remaining object types, Jupyter and pyplot *(since 0.7)*

Phase 6 of `ipc_plan.md`. It adds what the old pykst could do and the new
interface could not: the view items besides plots (13.1, 13.2), shared-axis
boxes (13.3), the rest of the plot dialog (13.4), data source options for
the ASCII and ssdb sources (13.5) and the data-range toolbar (13.6). The
client libraries gain asyncio, `reconnect()`, inline images for Jupyter and
a matplotlib-like `pykst.pyplot` (13.8).

Nothing here changes a message defined earlier; a client of protocol 0.6
fails `hello` with 0.7 only because during 0.x minor versions are
incompatible (section 5.1).

### 13.1 View items in general

#### 13.1.1 New properties of `view_item`

| property | type | default | meaning |
|---|---|---|---|
| `parent` | handle (view item) or `null` | `null` | the item this one is inside (13.1.2); `null` = directly on the tab |
| `rotation` | float | `0` | degrees, clockwise, about the item's centre, as in the dialog's *Dimensions* tab |
| `fixed_aspect` | bool | type-dependent | keep the width/height ratio when resized with the mouse. Pictures and SVGs cannot turn it off |
| `lock_to_data` | bool | `false` | only for an item whose `parent` is a plot: the item stays at the same data coordinates when the plot zooms (the GUI's *Lock Position to Data*). Setting it on an item not in a plot → `invalid_params` |
| `data_pos` | point | — | only for an item whose `parent` is a plot: the point kst pins to the data, in the plot's **data** coordinates (log and reversed axes included). For a label that is its bottom-left corner (bottom-right without `fix_left`), so text starts at the point; for other items, the centre. Setting it moves the item there and turns `lock_to_data` on; reading it gives the point whether locked or not (`null` on an item not in a plot). Setting it on an item not in a plot, or to a point that is not finite → `invalid_params` |

Types whose dialog has an *Appearance* tab (box, circle, ellipse, label,
legend, plot, line, arrow: `describe` lists which) also have:

| property | type | default | meaning |
|---|---|---|---|
| `fill_color` | color | from kst's defaults | fill colour (not for line, arrow) |
| `fill_style` | enum | from kst's defaults | `none`, `solid`, `dense_1` … `dense_7`, `horizontal`, `vertical`, `cross`, `b_diagonal`, `f_diagonal`, `diagonal_cross` (Qt brush styles; not for line, arrow) |
| `stroke_width` | float | from kst's defaults | outline (or line) width, in the dialog's units |
| `stroke_color` | color | from kst's defaults | outline (or line) colour |
| `stroke_style` | enum | from kst's defaults | `none`, `solid`, `dash`, `dot`, `dash_dot`, `dash_dot_dot` (as a curve's `line_style`) |
| `stroke_join` | enum | from kst's defaults | `miter`, `bevel`, `round` |
| `stroke_cap` | enum | from kst's defaults | `flat`, `square`, `round` |

"From kst's defaults": what the GUI would use for a new item of that type
(*Settings* and the dialogs' *Save as default*), so a scripted item looks
like one drawn with the mouse.

#### 13.1.2 Where an item goes: parents

A client says where an item belongs; kst does not guess from geometry.

- An item is created **directly on the tab** unless `parent` is given.
  Moving or resizing it (`pos`, `size`) never changes its parent.
- `parent` names an item that accepts children (a plot, box, ellipse, ...,
  on the same tab; else `invalid_params`). The child need not lie inside
  its parent: kst does not clip children to their parent, so a child
  sticking out is drawn. One exception: the part of a plot's child that
  lies over the plot's own margin (where its title and axis labels are) is
  hidden; outside the plot it shows again. A child moves, and is deleted,
  with its parent.
- Setting `parent` later moves the item into another item, or onto the tab
  with `null`, keeping its place on the tab. An item cannot be put inside
  itself or one of its own children (→ `invalid_params`).
- `pos` and `size` are always fractions of the **tab**, whatever the
  parent: a script never converts between coordinate systems. Reading
  them after the parent moved gives the new place. For data coordinates
  inside a plot, use `data_pos` (13.1.1).
- **Order:** within one `object.create` or `object.set`, `tab`, then
  `parent`, then `pos`/`size`, then `lock_to_data` and `data_pos` are
  applied, so `lock_to_data` and `data_pos` given with `parent` in the
  same call are valid. `pos` together with `data_pos` → `invalid_params`.
- A plot created without `pos` and `size` joins the tab's layout as
  before (section 8) and is directly on the tab.
- A legend is always its plot's child (13.2.2); the plots of a shared-axis
  box are always its children (13.3). Setting their `parent` →
  `invalid_params`.
- Deleting an item deletes its children, as in the GUI; `deleted` lists
  them.
- Taking an item out of a plot (setting `parent`) turns `lock_to_data` off.
- This differs from the GUI, where an item dropped with the mouse goes
  inside the topmost item that wholly contains it. Explicit parents are
  predictable in scripts (a label's size depends on font metrics and the
  window size, so whether it fits inside a plot is not), and allow what
  the drop rule does not (an item over a plot but not in it; a child
  sticking out of its parent). An item a user later drags with the mouse
  follows the GUI's rule, like any item.

A plot's data range is worked out when kst next updates (section 10.2),
not at once: to place an item by `data_pos` in a plot that has just been
given data, call `session.wait_for_data` first.

`size` is read-only for the types whose size follows from something else:
`label` (its text), `legend` (its entries), `circle` (`diameter`), `line`
and `arrow` (`start`, `end`). Setting it → `invalid_params`.

Fixing *Lock Position to Data* on log and reversed axes: kst placed a
locked item with a linear formula, so on a log or reversed axis a locked
item jumped when the plot redrew. kst now maps data to the plot as curves
are drawn, for items locked in the GUI too.

### 13.2 New view item types

| type | prefix | creatable | properties | methods |
|---|---|---|---|---|
| `label` | `D` | yes | `text` (required), `font_family`, `font_size`, `font_color`, `bold`, `italic`, `fix_left` | — |
| `legend` | `L` | yes | `plot` (create-only, required), `title`, `vertical`, `auto_contents`, `relations`, `font_family`, `font_size`, `font_color`, `bold`, `italic` | — |
| `box` | `D` | yes | (13.1 only) | — |
| `ellipse` | `D` | yes | (13.1 only) | — |
| `circle` | `D` | yes | `diameter` | — |
| `line` | `D` | yes | `start`, `end` | — |
| `arrow` | `D` | yes | `start`, `end`, `start_head`, `end_head`, `start_head_size`, `end_head_size` | — |
| `picture` | `D` | yes | `image` (required) | — |
| `svg` | `D` | yes | `image` (required) | — |
| `shared_axis_box` | `D` | yes | 13.3 | — |

Every type also has `tab`, `pos`, `size` (section 8) and 13.1's
properties. Without `pos`, a new item is centred on its tab (a legend:
where kst puts a new legend, at the top left of its plot). Without `size`:
a box or ellipse is 0.2 × 0.2 of the tab, a circle 0.1 of the tab wide, a
picture or SVG 0.2 wide (13.2.5).

`arrow` is a subtype of `line` (`describe`: `inherits`), so a client's
`line` type matches arrows too.

#### 13.2.1 `label`

- `text`: in kst's label syntax, as typed in the label dialog: `x^2`,
  `\alpha`, `\textbf{...}`, and `[V1:Max]`-style references to scalars,
  strings and vector statistics, which update with the data.
- `font_size`: points, as in the dialog (kst scales fonts with the window
  size by its usual rule). `font_family` `""` = kst's default font.
- `fix_left` (default `true`): when the text changes, the left edge stays
  put (otherwise the centre).
- `size` is **read-only** for a label: it follows the text and the font.
  Setting it → `invalid_params`.

#### 13.2.2 `legend`

A plot has at most one legend (it is the same thing as `show_legend`).

- `object.create {type: "legend", props: {plot: "P1", ...}}` shows the
  plot's legend and returns its handle. If the plot already shows one, that
  legend is returned and the other props given are set on it (as
  `object.create` of an already-open data source returns that source).
  `replace` is not accepted for legends (→ `invalid_params`): there is
  nothing to match by name. `describe` marks such a type with
  `"replace": false`.
- `object.delete` of a legend hides it (`show_legend` becomes false).
- New plot property `legend`: handle or `null`, read-only.
- `vertical` (default `true`): entries one under another, or side by side.
- `title`: `""` = none.
- `auto_contents` (default `true`): list every curve and image in the plot.
  Setting `relations` (list of handles of relations shown in the plot)
  turns it off; setting `auto_contents: true` again lists them all.

#### 13.2.3 `box`, `ellipse`, `circle`

- `circle`'s `diameter`: a fraction of the tab's **width**; the circle stays
  round on screen whatever the tab's shape. Its `size` is read-only.

#### 13.2.4 `line`, `arrow`

- `start`, `end`: points, fractions of the tab, **required** at creation.
  `pos` moves a line whole (keeping its length and angle), but not at
  creation: `pos` with `start`/`end` in `object.create`, or with either of
  them in one `object.set` → `invalid_params`. `size` and `rotation` are
  read-only (they follow from `start`/`end`).
- The line is drawn with the `stroke_*` properties.
- `arrow`: `start_head` (default `false`), `end_head` (default `true`),
  `start_head_size`, `end_head_size` (default `12`, in the dialog's units).

#### 13.2.5 `picture`, `svg`

- `image`, of the new value kind `image` (section 4): set from a **path**
  (a string; kst reads the file) or from the file's **bytes** (an `array`
  of dtype `u1`, section 9), in any format kst reads (PNG, JPEG, ... for
  `picture`; SVG for `svg`). Reading it gives the bytes kst keeps (PNG for a
  picture, the SVG itself for an svg). A file or bytes kst cannot read →
  `invalid_params`. `image` is `bulk` (section 5.6): an `object.get`
  without `props` leaves it out.
- The image is stored in the `.kst` file, as when inserted with the mouse;
  the file is not needed later.
- `fixed_aspect` defaults to `true`. Without `size`, the item is 0.2 of the
  tab wide, with the image's aspect ratio.

### 13.3 Shared-axis boxes: `shared_axis_box`

kst's *Create Shared Axis Box*: plots stacked so that they share an axis,
zooming together.

| property | type | default | meaning |
|---|---|---|---|
| `plots` | list<handle (plot)> | required, create-only | the plots it holds, at least one; all on the same tab, none already in a shared-axis box (→ `invalid_params`) |
| `share_x` | bool | from the plots | the plots share their x axis |
| `share_y` | bool | from the plots | the plots share their y axis |

`share_x` and `share_y` both `false` → `invalid_params`: delete the box to
break it. Given at creation, they are used as given, and only the shared
axes are matched: an axis not shared keeps each plot's own zoom (plots with
no data yet all show the same range, which would otherwise look shared and
be fixed). Otherwise kst decides from the plots' ranges, as when the GUI
makes a box.

- At creation the box takes the rectangle around its plots and lays them
  out as the GUI does. `tab`, `pos` or `size` given at creation →
  `invalid_params` (the plots decide). Setting `pos` or `size` later moves
  or resizes the box with its plots.
- `plots` is read-only after creation (the GUI's dragging plots in and out
  is not offered).
- **`object.delete` of a shared-axis box breaks it** (*Break Shared Axis
  Box*): its plots stay where they are, now directly on the tab, and are
  not in `deleted`. `cascade` does not change this. Deleting all its plots
  deletes the box.
- A plot's new read-only property `shared_axis_box` names the box holding
  it, or `null`.

### 13.4 Plot additions

New properties of `plot` (each `x_*` property has a `y_*` twin):

| property | type | default | meaning |
|---|---|---|---|
| `right_label` | string | `""` | as `title` (top), `x_label` (bottom), `y_label` (left); `""` = automatic |
| `font_family`, `font_size`, `font_color`, `bold`, `italic` | | from kst's defaults | the plot's font (the dialog's *Labels* tab, *Global font*): used by every label of the plot that uses the global font |
| `x_reversed` | bool | `false` | the axis runs from high to low (*Reversed*) |
| `x_time` | bool | `false` | *Interpret as* time |
| `x_time_interpretation` | enum | `ctime` | what the numbers are: `year`, `ctime`, `jd`, `mjd`, `rjd`, `ait`, `excel` |
| `x_time_display` | enum | `yyyy_mm_dd_hh_mm_ss` | how they are shown: `year`, `yyyy_mm_dd_hh_mm_ss`, `dd_mm_yyyy_hh_mm_ss`, `text_date`, `local_date`, `jd`, `mjd`, `rjd`, `custom` |
| `x_time_format` | string | `""` | Qt date/time format, used when `x_time_display` is `custom` |
| `x_timezone` | string | `"UTC"` | IANA name (`"Europe/Paris"`) or `"UTC"` |
| `x_base_offset` | enum | `auto` | *Base / Offset Mode*: `auto`, `on`, `off` |
| `x_label_rotation` | int | `0` | tick label rotation, degrees |
| `x_major_ticks` | enum | `normal` | `coarse`, `normal`, `fine`, `very_fine` |
| `x_minor_ticks` | int | `-1` | minor ticks between major ones; `-1` = automatic |
| `x_major_grid`, `x_minor_grid` | bool | `false` | draw grid lines |
| `x_major_grid_color`, `x_minor_grid_color` | color | from kst's defaults | |
| `hide_top`, `hide_bottom`, `hide_left`, `hide_right` | bool | `false` | *Hide Margins and Labels* on that side |
| `legend` | handle or `null` | — | read-only (13.2.2) |
| `shared_axis_box` | handle or `null` | — | read-only (13.3) |

New methods: `normalize_x_to_y` and `normalize_y_to_x` (no arguments):
the zoom menu's *Normalize X Axis to Y Axis* and its twin.

Smaller additions: curve `head_type` (int, the same symbols as
`point_type`). Images already have `z_range_spike_insensitive` (the dialog's
*Smart* range) since 0.2.

### 13.5 Data source options: `ascii_source`, `ssdb_source`

Two new subtypes of `data_source`, like `ipc_source` (section 11.7): a data
source read by the ASCII plugin is an `ascii_source`, one read by the ssdb
plugin an `ssdb_source`, and they carry that plugin's options as typed
properties (listed in `describe`). Other sources have no options (their
plugins have no configuration dialog).

- `object.create {type: "ascii_source", props: {file, ...options}}` opens
  the file with the ASCII plugin, with the options applied **before** the
  first read. `type: "data_source"` still lets kst choose the plugin, with
  its saved options for that file.
- A source that is not a file, such as an ssdb server, is named as its
  plugin names it (`ssdb://host:port`); kst and the clients pass such a
  name on as it is, where they make other names absolute paths. This also
  holds for `data_source`.
- A plugin missing from this kst (the ssdb plugin is optional) →
  `data_source_error`; the type is still in `describe`.
- If the file is already open, `object.create` returns that source (as
  before) and applies any options given, as setting them would. If it is
  open with another plugin (`object.create {type: "ascii_source"}` for a
  file kst reads as a dirfile) → `invalid_params`, `data.source_type`
  naming that plugin.
- **Setting an option** is the configuration dialog's *OK*: the source is
  re-read, and the vectors, scalars and matrices that read it are reloaded
  (fields may appear or vanish). Exception, as in the dialog: ssdb's
  `cache_budget_mb` is stored but applies at the next reload (a
  `frame_rate` change, `session.data_range {action: "reload"}`, or
  reopening).
- **Options are sticky**, as the dialog makes them: they are saved in the
  `.kst` file, and written to kst's settings for that file (ASCII) or
  server address (ssdb), so the next open of the file or server, in a
  script or in the GUI, uses them. Creating a source with options counts
  as setting them. Opening a `.kst` file never writes kst's settings (the
  options in the file apply to that session only), as before.

`ascii_source` options (the dialog's labels in brackets; line numbers count
from 1, as the dialog shows them):

| property | type | meaning |
|---|---|---|
| `comment_delimiters` | string | [Comment indicators] characters that start a comment |
| `data_line` | int | [Data starts at line] |
| `read_field_names`, `field_names_line` | bool, int | [Read field names from line] |
| `read_units`, `units_line` | bool, int | [Read units from line] |
| `column_type` | enum | `whitespace`, `fixed` (fixed width), `custom` (delimiter) |
| `column_delimiter` | string | for `custom` |
| `column_width` | int | for `fixed` |
| `column_width_is_const` | bool | [Each column has its own constant width] |
| `decimal_separator` | enum | `dot`, `comma` |
| `nan_value` | enum | [Interpret empty value as] `zero`, `nan`, `previous` |
| `index_field` | string | [Use field as X axis (INDEX)] the field used as the frame index |
| `index_interpretation` | enum | `none`, `ctime`, `seconds`, `formatted_time`, `fixed_rate` |
| `time_format` | string | for `formatted_time` |
| `data_rate` | float | samples per second, for `fixed_rate` |
| `time_offset` | enum | `date_time`, `file_date`, `relative` |
| `date_time_offset` | string | ISO 8601 UTC, for `date_time` |
| `relative_offset` | float | seconds, for `relative` |
| `update_type` | enum | [Update] `file` (on change), `timer`, `none` |
| `limit_file_buffer`, `file_buffer_mb` | bool, int | [Limit buffer size] |
| `use_threads` | bool | [Use threads] |

Defaults are the plugin's own; `describe` gives them.

`ssdb_source` options:

| property | type | meaning |
|---|---|---|
| `frame_rate` | float | Hz, > 0 (kst keeps it to 1 mHz); changing it reloads the source |
| `cache_budget_mb` | int | 16 to 1048576; setting it does not reload: applies at the next reload |

### 13.6 The data range: `session.data_range`

The *Range* menu and toolbar, applied to every data vector and matrix:

```json
{"method": "session.data_range", "params": {"action": "back"}}
```
→ `{}`

| param | type | default | meaning |
|---|---|---|---|
| `action` | enum | required | `back`, `forward` (by `scale` of the range shown), `read_from_end` (*Count from end*), `read_to_end` (*Read to end*), `reload` (re-read every data source) |
| `scale` | float | `1` | for `back` and `forward`: `0.2` is the small step (Alt+arrow) |

It changes data objects, so it waits at the execution gate (section 6.3).

### 13.7 Changes inside kst (no wire change)

- **Zooms are reported from the zoom code**, not found by polling the plots
  every 100 ms: `view.range_changed` (12.2.2) is unchanged on the wire,
  still merged per plot and sent at most every 100 ms.
- **Unknown top-level elements in a `.kst` file are skipped** with a warning
  in the log (the whole element, with whatever it contains), instead of
  making the file "malformed", so files written by a newer kst degrade
  gracefully. This helps only kst 3.3 and newer: 3.2.1 still stops at
  `<scripts>` (12.4).
- **A new plot copies the look of the plots on its tab, not how they map
  data.** Fonts, pens, grid lines, ticks and label rotation are copied as
  before; zoom mode, log, reversed, base offset and time display now start
  from kst's defaults. Before, a new plot next to a zoomed plot started
  fixed at a range that might not fit its data. This applies to every way
  of making a plot: `object.create`, the curve and other dialogs, the data
  wizard.

### 13.8 Client libraries

Not wire protocol.

#### 13.8.1 pykst: new types

The generated layer gains `Label`, `Legend`, `Box`, `Ellipse`, `Circle`,
`Line`, `Arrow`, `Picture`, `Svg`, `SharedAxisBox`, `AsciiSource` and
`SsdbSource`, with factory methods as for other types
(`k.label(text="x^2", pos=(0.3, 0.2), font_size=14)`,
`k.shared_axis_box(plots=[p1, p2], share_y=False)`,
`k.ascii_source(file="run.txt", data_line=3, column_type="custom", column_delimiter=",")`; factory arguments are keywords, as for every type).
`Picture`/`Svg` take `image=` as a path (`str`/`pathlib.Path`, sent as a
path) or `bytes`. `k.data_range("back", scale=0.2)`.

#### 13.8.2 pykst: asyncio

The blocking API stays as it is (property access on a local socket is
fast, also in notebooks). What asyncio adds is waiting for events without
a thread, on the event loop the program (or the Jupyter kernel) already
runs:

```python
w = k.watch(data=True, clicks=True)
async for ev in w:                      # or: ev = await w.next_async(timeout=5)
    ...

@k.on("click")
async def clicked(ev):                  # an async handler: runs on the event loop
    await asyncio.sleep(0.1)            # that was running when it was registered
    ev.plot.title = f"clicked at {ev.point}"

await k.wait_for_data_async()
png = await k.export_async(format="png")
r = await k.call_async("session.info")  # any method, low level
await k.wait_closed()                   # until the connection closes
```

- Plain (non-async) handlers keep running on pykst's dispatcher thread, as
  in phases 3 and 5. An `async def` handler is scheduled with
  `asyncio.run_coroutine_threadsafe` on the loop that was running when it
  was registered; registering one with no loop running → `RuntimeError`.
  In Jupyter a loop always runs, so handlers registered in a cell run
  between and during later cells. An exception in an async handler is
  logged (with its traceback) as soon as the handler ends, as for plain
  handlers, not lost.
- A watcher binds to an event loop only when first used asynchronously
  (`async for`, `next_async`), on the loop running then, so a watcher made
  before `asyncio.run()` works inside it. One watcher is used from one loop.
- Blocking calls inside an async handler are allowed; they hold the loop
  for one round trip.
- The reader thread stays: replies and events are still separated there,
  and the asyncio side is fed with `loop.call_soon_threadsafe`.

#### 13.8.3 pykst: `reconnect()`

For a long-lived client (a notebook kernel) that outlives kst:

```python
k = pykst.start(file="flight.kst")
...                                     # kst is quit, crashes or is restarted
k.reconnect(timeout=30, restart=False)  # restart=True: start kst again
```

1. It finds the session by the rule the original `connect()`/`start()`
   used: the same session name, `file=`, or socket. With `restart=True`,
   and only for a kst that pykst started, it starts kst again with the
   same arguments. It waits up to `timeout` seconds for the socket.
2. It restores what the client had set up: the client name, `watch`
   settings and actions (same ids, text, icons; the same Python
   handlers). `@k.on(...)` callbacks live in Python and keep working. **Streams are
   not reopened**: a stream has its own connection, usually fed from
   another thread, and reopening starts a new run (11.2), which its
   producer must know about. Its next `append` raises `ConnectionClosed`;
   the program calls `s.reopen()` (the same fields and options) when it is
   ready. Same in kstrs.
3. Existing objects keep their handles. If kst opened the same `.kst`
   file, `P1`, `V3`, ... are the same objects again (short names are saved
   in the file); otherwise using one raises the usual `no_such_object`.
   Temporary objects are always gone (section 10.4).
4. `@k.on("disconnect")` callbacks run when the connection is lost;
   `@k.on("reconnect")` callbacks run after a reconnect, so the script can
   rebuild what it needs.
5. `pykst.connect(..., auto_reconnect=True)` (default `False`): a call
   made when the connection is **already known to be gone** first tries
   `reconnect()` once (without `restart`), then is sent. A request that
   was in flight when the connection broke is never sent again (it may
   have been carried out): it raises `ConnectionClosed`, and the next
   call reconnects.

#### 13.8.4 pykst: Jupyter display

- Every view item object has `_repr_png_()`: `session.export {item, format:
  "png", size}`. A notebook cell ending in a plot (`p`) shows a picture of
  it, drawn by kst.
- `pykst.display_size = (640, 480)` (pixels) sets the size.
- `k.snapshot(tab=None, size=None)` returns a `Snapshot` of a whole tab
  (default the current one): `.png` (bytes), `.save(path)`, and
  `_repr_png_()`.
- These are still pictures: re-run the cell to refresh; the kst window
  stays the live view. Live widgets (ipywidgets) are not offered.

#### 13.8.5 `pykst.pyplot`

A thin, hand-written, matplotlib-like layer over the generated API,
replacing the old `pykstplot.py`. It keeps one implicit client
(`pyplot.client()`: connects to a running kst, else starts one; or
`pyplot.use(k)`), a current figure (a tab) and current axes (a plot).

```python
import numpy as np
import pykst.pyplot as plt

x = np.linspace(0, 10, 1000)
plt.subplot(2, 1, 1)
plt.plot(x, np.sin(x), "r-", label="sin")
plt.plot(x, np.cos(x), "b--", label="cos")
plt.legend(); plt.grid(True); plt.title("waves")
plt.subplot(2, 1, 2)
plt.semilogy(x, np.exp(x), "k.")
plt.xlabel("time (s)"); plt.ylim(1, 1e4)
plt.savefig("waves.png")
plt.show()
```

| function | does |
|---|---|
| `figure()` | a new tab, made current |
| `subplot(nrows, ncols, index)` (also `subplot(211)`) | the plot at that grid place on the current tab, created if needed (by `pos`/`size`, with a blank title rather than kst's automatic one) |
| `gca()`, `gcf()` | the current `Plot`, the current tab index |
| `plot(x, y, fmt, **kw)`, `plot(y)` | a curve; NumPy data become editable vectors, pykst vectors are used as they are. `fmt`: colour `bgrcmykw`, marker `.,o+x*sDd^v` (a marker alone draws points without lines), line `-`, `--`, `:`, `-.`; keywords `color`, `linewidth`/`lw`, `marker`, `markersize`/`ms`, `linestyle`/`ls`, `label`. Returns the `Curve` |
| `semilogx`, `semilogy`, `loglog` | `plot` with log axes |
| `errorbar(x, y, yerr=, xerr=, fmt=)` | a curve with error vectors |
| `hist(data, bins=10, range=)` | a histogram and its bar curve |
| `imshow(array, cmap=, vmin=, vmax=, origin="upper")` | an editable matrix and its image (`cmap`: a kst palette name). As in matplotlib, row 0 is at the **top** by default (pyplot flips the rows, since kst puts row 0 at `y_min`, section 8.1); `origin="lower"` keeps kst's order |
| `text(x, y, s)` | a label in the current plot (`parent`) at data coordinates (`data_pos`) |
| `xlabel`, `ylabel`, `title` | the plot's labels |
| `xlim`, `ylim` | fixed ranges (no argument: read the range shown) |
| `xscale`, `yscale` | `"linear"` or `"log"` |
| `grid(on=True)` | major grid lines |
| `legend()` | show the legend |
| `clf()` | delete the current tab's view items |
| `savefig(fname, size=)` | `session.export` of the current tab |
| `show()` | in Jupyter, display the current figure inline; elsewhere nothing (kst's window is already showing it) |

It covers what the old `pykstplot` did (plot, semilogx/y, loglog,
labels, title, figure, subplot, show, savefig) and the common rest;
anything else is reached through `gca()` and the full API.

#### 13.8.6 kstrs

- The new types through the generic `create`/`get`/`set`/`call`, plus typed
  helpers `label(text)`, `legend(plot)`, `shared_axis_box(&[plots])` and
  `data_range(DataRange, scale)`.
- `reconnect(timeout, restart)`: as pykst's points 1–3 (client name,
  `watch_view`/`watch` settings and actions restored). Open `Stream`s must
  be opened again by the program (`Stream::reopen`). No automatic
  reconnect.
- No async API (decided 2026-12-16): blocking only; programs that use an
  async runtime call kstrs from `spawn_blocking`.

### 13.9 Decisions and open questions

- *(decided 2026-12-16, by the user)* Scope of phase 6 as in this section:
  view items, shared-axis boxes (deleting one breaks it), the rest of the
  plot dialog's axis tab, right label, both normalize methods, ASCII and
  ssdb options, Python asyncio for events and waits (no async copy of the
  generated API), `reconnect()`, `_repr_png_`, `pykst.pyplot`.
- *(decided 2026-12-16, by the user, after a review by another model)*
  Parents are explicit (`parent`, read-write), not the GUI's drop rule
  (13.1.2). Options set by a script are sticky, as the dialog makes them
  (13.5). Also from that review: `data_pos`; legends return the existing
  one instead of `replace`; `image` is bulk; `start`/`end` required;
  streams not reopened by `reconnect()`; `auto_reconnect` never resends;
  `imshow` defaults to `origin="upper"`.
- *(decided 2026-12-16)* Out: generated matrices (an editable matrix does
  the same for scripts), layout boxes, kstrs async, the old Button and
  LineEdit (replaced by actions), options of other data sources (their
  plugins have none).
- Data source options are typed subtypes (`ascii_source`, `ssdb_source`)
  rather than one untyped `options` object, so `describe`, the generated
  clients and the docs list them.

## 14. Conformance

`tests/ipc/` holds the conformance tests. They start a private headless kst
(`--headless --ipc-socket ... --ipc-owned`) and drive it through both
clients, so each phase is tested in Rust and Python against the same server.
Low-level tests (framing, malformed input, ordering, gate) use raw sockets.
