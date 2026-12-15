# Kst IPC Protocol

Status: phase 1 **reviewed 2026-12-05** (protocol version `0.1`); phase 2
additions (binary attachments, array values, editable vectors and matrices,
images, export; protocol version `0.2`) **reviewed 2026-12-10**; phase 1b
additions (data-object plugins, spectrograms; protocol version `0.3`)
**reviewed 2026-12-10** (section 8.2). Phase 3 additions (live updates:
notifications for polling, temporary objects, `replace`, notifications,
the event monitor; protocol version `0.4`; section 10) **reviewed 2026-12-14**.
Phase 4 additions (streams; protocol version `0.5`; section 11) **draft
2026-12-14, not reviewed**.
See `devel-docs/ipc_plan.md` for the design and its rationale.
Until the protocol is declared final it stays at `0.x` and may change.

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
  launches *(used from phase 5; set from phase 1)*.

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
*(phase 5)* `action`, view events. Clients must ignore events they do not
know.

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
 "params": {"protocol_versions": ["0.5"],
            "client": {"name": "pykst", "version": "3.0.0", "language": "python"}}}
```
```json
{"jsonrpc": "2.0", "id": 0, "result": {
  "protocol_version": "0.5",
  "kst_version": "3.2.1",
  "instance": {"id": "4711-1764950400123", "pid": 4711, "start_time": "2026-12-05T14:00:00.123Z"},
  "session": {"name": "flight", "file": "/home/u/flight.kst", "private": false,
              "headless": false, "socket": "/run/user/1000/kst/4711.sock"},
  "client_id": 3,
  "limits": {"max_json_length": 67108864, "max_frame_length": 1073741824,
             "max_blobs": 65536}}}
```

- `protocol_versions`: every version the client can speak. kst picks the
  highest one it also speaks, or fails with `version_mismatch` (data:
  `server_version`, `client_versions`) and keeps the connection open so the
  client can read the error.
- Compatibility rule: for `1.x` and later, a server speaking `M.n` also
  speaks every `M.m` with `m ≤ n`, so a client lists e.g. `["1.0"]` and works
  with any `1.x` server, feature-detecting through `describe`. During `0.x`
  every minor version is treated as incompatible with every other.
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
  "protocol_version": "0.5",
  "kst_version": "3.2.1",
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
| `session.watch` | `{data?, ui?}` | `{generation, serial}` | Notifications on/off: section 10.1 *(since 0.4)*. |
| `session.notify` | `{message, level?, timeout_ms?}` | `{}` | Section 10.5 *(since 0.4)*. |

`stream.open`, `stream.append`, `stream.close`, `stream.delete`, `stream.list`: section 11
*(since 0.5)*.

Session properties (`session.get`/`set`, also listed in `describe` under the
pseudo-type `session`):

| prop | type | access |
|---|---|---|
| `name` | string | rw |
| `current_tab` | int | rw |
| `paused` | bool | rw |
| `update_period_ms` | int | rw |
| `window_state` | enum `normal`, `minimized`, `maximized`, `hidden` | rw (ignored when headless) |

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
`session.notify`, and (*since 0.5*) `stream.list`. `stream.append` is not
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
data stays (section 11.2).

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
pictures come after that.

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

## 12. Conformance

`tests/ipc/` holds the conformance tests. They start a private headless kst
(`--headless --ipc-socket ... --ipc-owned`) and drive it through both
clients, so each phase is tested in Rust and Python against the same server.
Low-level tests (framing, malformed input, ordering, gate) use raw sockets.
