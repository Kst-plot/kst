# Plan: A New Scripting IPC for Kst (replacing pykst)

Status (2026-12-22): **phases 0 to 6 are merged into master** (phase 6
merged 2026-12-17; its spec is `ipc_protocol.md` section 13; all its
hand-tests passed, the ssdb source options last, by the user from pykst on
2026-12-22). **Packaging is
built and tested** (decisions under "Clients"; steps in
`releasing_clients.md`): pykst 3.0.0rc1, to test the publishing workflow
right before the release, then pykst 3.0.0 and kstrs 0.1.0 with kst 3.3.0;
`python3-pykst` on `UBUNTU-NOBLE`. The protocol is now **`1.0`**,
declared stable for the kst 3.3.0 release, the first with the new IPC;
there is no release before that. Master is version 3.2.90.
The status-bar messages rework is done (`messages_plan.md`). The protocol is
specified in `devel-docs/ipc_protocol.md`; the table under "Phasing" has
each phase's state. Decisions below were agreed in a design discussion on
2026-12-04 and refined since; items under "Open questions" are not decided.

## Motivation & Current State

Kst's scripting interface (pykst) is a Python 2 library talking to kst over an
ad-hoc text protocol. It is flaky and hard to extend.

**Pieces:**
- Server: `src/libkstapp/scriptserver.{h,cpp}` (`ScriptServer`, ~90 global
  commands in a hand-written `QMap<QByteArray, member-fn>`), plus per-type
  `*ScriptInterface` classes in `src/libkst/` and `src/libkstapp/`, each with
  its own string→method map.
- Client: `pyKst/pykst.py` (~3750 lines of hand-written wrappers),
  `pyKst/pykstplot.py` (matplotlib-like layer), `pyKst/demo/`.
  Python 2.7 only; requires PyQt4 or PySide (Qt4) just to open a socket.

**How it works / what's wrong:**
1. **Transport:** `QLocalSocket`/`QLocalServer`, named `<user>` or
   `<name>--<user>`. Qt's default places the socket in `/tmp` with
   umask-derived permissions — other local users can likely connect
   (unverified). Since the API can read/write arbitrary files, that is a real
   security hole.
2. **No framing:** the client writes, then reads whatever bytes are available;
   the server does `s->read(1000000)` per `readyRead`. Partial reads or
   coalesced messages desync the conversation. Probably the main source of
   flakiness.
3. **No serialization:** commands look like `setName(foo)`; args are split
   naively on `(`, `)`, `,` (`ScriptInterface::getArgs`). No quoting, no types.
   Replies are untyped strings; errors are just strings
   (`"Unknown command!"`); handles are parsed out of reply text.
4. **Modal state:** `beginEdit(handle)` / command / `endEdit()` sets a single
   server-global `_interface`. Three round trips per property; unsafe with
   more than one client.
5. **Bulk data via temp files:** numpy arrays are written with `tofile()` and
   kst is told `load(/tmp/...)`. float64 only.
6. **Callbacks:** buttons / line-edits (removed in the new design) use a second socket and an
   `attachTo(handle)` sub-protocol.
7. **Everything is hand-maintained** — no schema linking C++ and client.

---

## Design Decisions

### Scope
- **No backwards compatibility.** The old ScriptServer text protocol, the
  `*ScriptInterface` classes, and `pyKst/` are to be **removed entirely**.
- **Linux first.** macOS/Windows later (QLocalServer keeps the door open).
- **Remote use via ssh** forwarding of the Unix socket
  (`ssh -L local.sock:remote.sock`, `ssh -R` for remote notebook kernels).
  No TCP, auth, or TLS in kst.
- **Single-threaded / blocking is acceptable** for now: requests are handled on
  the GUI thread; a long call (e.g. opening a big file) blocks the GUI.
  Multi-threading is a future project.

### Language-agnostic protocol
The protocol is a documented spec, not "whatever pykst does". Python and Rust
clients are developed together to keep it honest.

- **Transport:** Unix domain socket (QLocalServer on the kst side; plain
  `AF_UNIX` in clients — no Qt needed in clients).
- **Framing:** 4-byte length prefix per frame.
- **Messages:** JSON-RPC 2.0. Requests `{id, method, params}`; responses
  `result` or `error`; messages without `id` are server→client notifications.
  JSON-RPC batches supported.
- **Binary attachments:** a frame may carry a JSON header followed by raw
  binary blobs, referenced from JSON as
  `{"$blob": 0, "dtype": "f8", "shape": [1000]}`. Used for vectors, matrices,
  images, stream data, and exported graphics. No temp files.
  Accept non-f64 dtypes (f4, u2, i4, ...) and convert in kst.
- **Handshake:** `hello {protocol_version, client_name}` → kst version,
  protocol version, session info. Mismatch → clear error.
- **Self-description:** `describe` returns every type, property (type, enum
  values, read-only), method, and docstring. Used to generate client bindings,
  stubs, and docs.
- **Naming:** snake_case on the wire. Enums as strings (`"dash"`, `"log"`),
  colors as `"#rrggbb"` or Qt color names.

### Generic object model
Replace ~90 bespoke commands with a small generic set, backed by a per-type
property/method registry in C++:

```
object.create  {type, props}            -> {handle}
object.get     {handle, props: [...]}
object.set     {handle, props: {...}}
object.call    {handle, method, args}
object.list    {type}
object.delete  {handle}
session.*      tabs, open/save, export, pause, update period, window, info
describe
```

- Adding a property = one registry entry; appears in `describe`, both
  clients, and docs, and is validated server-side.
- **Every call names its target** — no `beginEdit`/`endEdit`, no server-global
  edit state.
- **Handles are kst short names** (`V3`, `P2`) — stable, visible in the GUI.
  Relies on the short-name uniqueness work (merged 2026-12-03). Separate lookup
  by descriptive name.

### What gets exposed
Rule: anything a user can do in a kst dialog, organised by kst's object types.
Priority order:

1. **Session:** hello, tabs, open/save `.kst`, export, pause/resume, update
   period, window state, `describe`, `notify`.
2. **Data sources as first-class objects** (new): open, list fields, frame
   count, config options.
3. **Primitives:** data / generated / editable vectors, scalars, strings,
   matrices; binary reads by frame range.
4. **Data objects:** equations, histograms, spectra, and **generic plugins**
   (inputs/outputs/params from `describe`, replacing hardcoded
   LinearFit/SumFilter classes).
5. **Relations:** curves, images.
6. **View:** plots (axes, ranges, labels, log, time display), layout,
   annotations (label, legend, box, line, arrow, picture).
7. **Live:** subscriptions, streams, events, actions.

Target for the first release: 1–5 plus plots and curves; the rest soon after
(cheap once bindings are generated).

### Error handling
- Structured errors: `{code, message, data: {method, param, object, hint}}`.
- Small fixed code set, e.g. `NoSuchObject`, `InvalidParam`, `UnknownMethod`,
  `DataSourceError`, `VersionMismatch`, `Internal`.
- Params validated against the registry before calling into kst, giving
  messages like: `vector.load: param 'data' must be 1-D, got shape (3,4)`.
- Failures inside kst (data source won't open, bad equation) must come back as
  errors, not as text in a result.
- Clients map codes to exception types (Python: `KstError` →
  `NoSuchObjectError`, ...; Rust: `kstrs::Error` enum).
- Connection-level errors are distinct and immediate: kst not running, kst
  died mid-call (`ConnectionClosed`), timeout. Never a silent 300 s hang.

### Session discovery
- Each kst instance listens on `$XDG_RUNTIME_DIR/kst/<pid>.sock` and answers
  `session.info`: session name, pid, loaded `.kst` file, start time, last focus
  time. (A sidecar `.json` beside the socket is an alternative.)
- `kst.connect()` resolution order:
  1. explicit name or path (`connect("name")`, `connect(file="flight.kst")`);
  2. `$KST_SESSION` (set by kst for processes it launches);
  3. exactly one session running → use it;
  4. several → error listing them (`connect(most_recent=True)` opt-in);
  5. none → error, unless `connect(start=True)` / `start(...)`.
- `kst.sessions()` lists sessions. GUI shows the session name and offers
  "copy connect snippet".
- Stale sockets detected (pid gone / refused) and cleaned up.
- Headless, client-owned sessions are private (not listed).

### Security
- Trust boundary is **the same user** (the API can read/write files by design).
- Socket in `$XDG_RUNTIME_DIR` (0700) or a 0700 fallback directory;
  `QLocalServer::UserAccessOption`; optional `SO_PEERCRED` uid check.
- Remote: ssh forwarding only.
- **Session-launched scripts** (use case iii) are a code-execution vector:
  opening someone else's `.kst` must not silently run code. See below.

### Live updates: notify-then-fetch
- Hook: `UpdateManager::doUpdates()` already runs update cycles with a global
  serial and emits `objectsUpdated(serial)`; every object has
  `serialOfLastChange()`.
- At the end of each cycle, for each subscription check
  `serialOfLastChange() == serial`; send **one** notification per cycle per
  client: `changed {serial, handles: [...]}`. Rate is naturally bounded by
  kst's update rate.
- **Client fetches** what it wants. Rationale:
  - no slow-subscriber problem: a subscription already notified but not yet
    fetched is not notified again, so a stuck client costs kst nothing and
    kst never blocks or buffers without limit;
  - each client picks its own rate;
  - a multi-object fetch in one request is automatically consistent (requests
    and update cycles both run on the GUI thread, so a request can never span
    an update);
  - the extra round trip (~20–50 µs) is irrelevant against 33 ms at 30 Hz.
- **Fetching only new data without per-client state in kst:** fetch by
  absolute frame number ("frames ≥ F of V3"); the client library tracks F.
- Expected load: e.g. 6 fields × 1 kHz at 5–30 Hz updates ≈ 48 KB/s — trivial.
- **Alerts:** v1 builds them from kst's own derived objects (equation /
  `max()` scalars) plus change subscriptions. Edge-triggered threshold alerts
  (with hysteresis) are a possible later layer.
- Subscriptions are tied to the connection; deleted objects produce a
  `deleted` event.
- **Session-level events:** `session.cleared`, `session.loaded`, object
  deleted — so clients can re-establish subscriptions when the user opens a
  different `.kst`.
- **Events in general** share the request connection (clients set them aside
  while waiting for a reply). The spec may allow a separate events-only
  connection for simpler clients.

### Streaming data in: the stream data source
Producers (e.g. a Rust simulation) push data into an **in-memory data
source**, fed over the same IPC connection, rather than into editable vectors.
That way streams get frames, count-from-end / last-N, skip/average, the data
wizard, equations over fields, and save/reload of `.kst` layouts.

- `stream.open {name, fields: [{name, spf}], frame_rate?}`; exposed to kst as
  a data source with pseudo-path `stream:<name>` (verify the data source plugin
  manager accepts a non-file path).
- **Data model:** frames with **per-field samples-per-frame, default 1**
  (dirfile/ssdb model; kst's data source API already uses spf). Simple senders
  never mention spf. A batch for a field is N × spf samples. Fields may arrive
  independently; available frames = the minimum across fields. Rates with no
  common divisor → separate streams, each with its own time field.
- Fields exist as soon as the stream is opened (frame count 0), so plots can be
  built before data arrives.
- No field-layout change mid-stream in v1; reopening = reset (new run). Reset
  reuses kst's existing "file was truncated" handling.
- **Data outlives the producer:** on disconnect, the cached data stays.
- Saved `.kst` files referencing `stream:<name>` wait for the producer to
  reconnect.
- **Cache limit:** per stream, in bytes, with a decently large default (e.g.
  1 GiB, or a fraction of RAM if smaller). Settable in the data source config
  dialog **and** over IPC (`stream.set_cache_limit`); whoever set it last wins;
  both show the current value.
- **Eviction:** keep **absolute frame numbers**; evicted frames read as NaN.
  "Last N frames" vectors are unaffected; fixed-range vectors show a gap
  rather than drifting.
- **Backpressure:** the OS socket buffer; a producer that outruns kst blocks
  on write.
- Shared-memory ring buffer: deferred; only if measurements demand it.

### UI events and client-registered actions
- **Button and line-edit view items are removed** (decided 2026-12-04):
  `ButtonItem`, `LineEditItem`, and the `attachTo` sub-protocol go with the
  old ScriptServer. Rationale: they were the start of a GUI toolkit inside the
  plot canvas (an endless project, done worse than Qt/egui/web), and they mix
  lifetimes — a saved `.kst` keeps buttons that do nothing once the script is
  gone. Control and display stay in separate windows; the IPC makes them work
  together. No `.kst` files are believed to use these items, so no
  load-compatibility handling is needed.
- **Client-registered actions:** a client adds entries to the plot/curve
  right-click menus, **and to a kst toolbar or menu**
  (e.g. `k.action("Start run", where="toolbar")`); selecting one sends an
  event (for context actions: plot, curve under cursor, and selection).
  Actions vanish when the client disconnects and are never saved in the
  `.kst`. This replaces what buttons were for.
- Integrated control + display is covered by: client drives display (tabs,
  ranges, layouts, `notify()`); display drives client (actions, selection,
  clicks); status indicators via existing view items (box colour, label
  text); a control-panel app launched with the session.
- View events: clicks on plots/images (pixel or data coordinates).
- **New GUI feature:** an x-range selection tool (e.g. shift-drag highlights a
  region). **Deferred (decided 2026-12-15):** it becomes a kst GUI feature of
  its own, designed for interactive use first, after the IPC work and the
  3.3.0 release. Scripting then adds a selection property, a
  selection-changed event and the selected range in context-action events
  (an additive protocol change). Until then, context-action events carry the
  plot's visible x range, so "zoom to the region, right-click, fit" covers
  use case v.
- Zoom/range-change events during drags are coalesced (latest value wins).

### Object lifetime options
- **`temporary=True`:** client-owned helper objects, deleted on disconnect,
  never saved in the session.
- **`replace=True`:** update an existing result in place (refitting replaces
  the fit curve); these objects are permanent and saved.
- Replacing a matrix/vector's data in place, including changing its size,
  keeps the image/curve/plot using it.

### Session-launched scripts
A `.kst` file may declare companion processes to launch on load.
- **Trust prompt:** first launch shows the exact command and asks (*Run
  Once*, *Run and Trust*, *Don't Run*). **Changed 2026-12-15:** trust is a
  per-user grant for the pair (canonical folder of the `.kst` file, exact
  command); any `.kst` in that folder with that command runs it; another
  folder or another command asks again. No file hashes: they would protect
  only the top-level script, not what it imports or calls, and re-prompt at
  every edit; trusting a command is like running any script of one's own.
  See `ipc_protocol.md` 12.4.4.
- kst sets `$KST_SESSION` for the child; sends SIGTERM when the session closes
  or kst exits; child stdout/stderr go to kst's debug log; optional restart on
  crash.

### Headless operation
- `kst.start(headless=True)` runs kst with `QT_QPA_PLATFORM=offscreen`, as a
  private, client-owned session: kst exits when the client disconnects or
  dies; several can run in parallel.
- **`wait_for_data()`:** force an immediate update
  (`UpdateManager::doUpdates(forceImmediate)`) and return once nothing is
  pending, so exports never capture half-loaded data.
- **Export** to file or **to bytes** (binary attachment); failures are errors.
  Simple cases may also be served by kst command-line options.

### Plot ranges vs. data updates
Setting a range makes that axis fixed; after that neither data updates nor
the script may reset the user's zoom. Scripts can read the current view
(`p.x.range`). Need to check how kst currently switches auto→fixed on zoom.

---

## Clients

**Names (decided 2026-12-04):** Python package **`pykst`** (import name also
`pykst`; users write `import pykst as kst`; versions start at 3.x so it is not
mistaken for the old Python 2 package). Rust crate **`kstrs`**. Neither is
called plain `kst`: they are interface libraries, not kst itself (and `kst` is
taken on PyPI). Both names were free on PyPI / crates.io as of 2026-12-04;
not yet reserved.

**Development and distribution (decided 2026-12-04):**
- **Developed in the kst git repo:** protocol spec, `clients/python/`
  (pykst, own `pyproject.toml`), `clients/rust/` (kstrs, own `Cargo.toml`
  with `repository` pointing at the kst repo). Server and client changes land
  in the same PR; CI runs the conformance suite against headless kst with both
  clients.
- **Distributed through the normal registries:** pykst on PyPI (one pure
  `py3-none-any` wheel), kstrs on crates.io (`kstrs = "..."` in a user's
  `Cargo.toml`). Published by GitHub Actions on prefixed tags (`pykst-v*`,
  `kstrs-v*`; kst itself keeps `v*`), using PyPI trusted publishing.
- **Also a `python3-pykst` deb** built from the kst source package, because
  PEP 668 blocks system-wide `pip install` on current Debian/Ubuntu.
- **Generated binding code is checked in** (regenerated from a registry dump,
  e.g. `kst --dump-schema`; CI checks it is current), so building the PyPI /
  crates.io packages never requires kst.
- **Versions are independent of kst's.** Compatibility is carried by a
  separate **protocol version** (`major.minor`) advertised in `hello`; each
  client declares the range it supports. Major mismatch → clear error; within
  a major, clients feature-detect via `describe`. Users will routinely mix a
  newer client with an older distro kst and vice versa. pykst starts at 3.0,
  kstrs at 0.1.
- **Packaging deferred (decided 2026-12-10).** The PyPI, crates.io and
  `python3-pykst` deb work above is not part of phase 2; it comes in a later
  phase. Suggested when it is done: the deb pins kst to the same version while
  the protocol is 0.x, `>=` from 1.0.

**Packaging (decided 2026-12-18, by the user):**
- **Protocol `1.0` for kst 3.3.0.** `0.7` as it stood is declared final;
  within 1.x only additions, which clients find through `describe`
  (spec section 5.1). So any pykst 3 / kstrs 0.1+ works with any kst from
  3.3.0 on, and the deb needs only `kst (>= 3.3.0)`. The `0.x` versions were
  development versions, never released.
- **Names reserved early with pre-releases**, pykst `3.0.0rc1` and kstrs
  `0.1.0-rc.1` (pip and cargo skip pre-releases unless asked), uploaded by
  the user once the packaging is tested; they need a kst built from master.
  **Changed 2026-12-22** (the release follows at once): only a pykst rc, the
  same day, to test the workflow and PyPI trusted publishing before
  `pykst-v3.0.0`; no kstrs rc (crates.io takes the first version by hand
  anyway, so an rc tests nothing more): kstrs 0.1.0 is uploaded by hand at
  the release.
- **Publishing:** pykst from GitHub Actions (`.github/workflows/clients.yml`)
  on a `pykst-v<version>` tag pushed to github.com/Kst-plot/kst (the user's
  own repository; KDE's read-only mirror is github.com/KDE/kst-plot, and the
  workflow runs only in Kst-plot/kst), with PyPI trusted publishing: a pending
  publisher, so even the first upload needs no token. invent's GitLab CI is
  not used: PyPI supports self-managed GitLab only in beta, and its CI has no
  network for cargo. kstrs: crates.io needs the first version uploaded by hand
  (`cargo publish`, with a token the user makes); later versions can come
  from the same workflow on `kstrs-v<version>` tags once a trusted publisher
  is set up. Client tags go to both remotes (github publishes; invent keeps
  the record). kst's own tags
  (`3.3.0`, no `v`) are untouched.
- **Docs:** pykst's manual on Read the Docs (`.readthedocs.yaml`,
  pykst.readthedocs.io; needs only Sphinx and NumPy); kstrs on docs.rs.
- **`python3-pykst` deb** from the kst source package on `UBUNTU-NOBLE`;
  version = kst's, `Architecture: all`, depends `python3-numpy`,
  `kst (>= 3.3.0)`. Changes made by Claude on a local branch, reviewed and
  pushed by the user. **No kstrs deb**: Rust programs take it from crates.io.
- pykst builds with **hatchling** (not setuptools): the SPDX `license` string
  needs setuptools >= 77, the table form stops being accepted in 2027, and
  noble builds the deb with its own hatchling 1.21.
- **As built (2026-12-18).** Checks: `clients/check_packages.sh` builds the
  sdist, wheel and crate, runs `twine check --strict` and `cargo package`,
  and tests each as installed (the wheel in a fresh venv with the sdist's
  tests; the packed crate's tests), against a headless kst;
  `tools/check-debs-in-podman.sh` builds the debs in podman on an Ubuntu
  series, runs lintian, and tests them in a fresh container. Both passed on
  the dev machine and on noble (Python 3.12, cargo 1.75) and resolute
  (Python 3.14, cargo 1.93); lintian finds nothing in `python3-pykst`. The
  workflow pins its actions to exact versions, checks that the tag names the
  package's version, and skips a kstrs version already on crates.io. The
  GitHub environments accept only their own tags (`pykst-v*`, `kstrs-v*`).
  The release replaces the old Python 2 page at kst-plot.kde.org/pykst/.

**Old-kst detection (decided 2026-12-10, phase 2).** kst 3.2.1, the current
release, has no IPC; the first kst with IPC will be released as 3.3.0, along
with pykst. Clients rely only on the protocol version whenever kst reports one
(`hello`). When it does not (no socket appears after `start()`, or the process
exits early), the client runs `<kst> --version`, which every kst of the last
10+ years supports, and turns the answer into a useful error, e.g. "kst 3.2.1
at /usr/bin/kst has no scripting interface; pykst needs kst 3.3.0 or newer".
A `connect()` that finds no session mentions that older kst windows can't be
scripted. Same in pykst and kstrs.

### Python (pykst replacement)
- Python 3, pure stdlib transport (`socket` AF_UNIX), numpy for arrays,
  `pyproject.toml`, type hints.
- Thin hand-written core + class layer generated from `describe` (checked-in
  generated code or `.pyi` stubs so IDE completion works without a running
  kst).
- Properties instead of `set_x()`/`x()`; keyword args at creation.
- Background reader thread separates replies from events; event API as
  iterator, callbacks/decorators, and **asyncio** (`await`, `async for`) —
  needed for Jupyter.
- `k.batch()` context manager: one round trip, holds redraws while building
  layouts.
- `reconnect()`; no idle timeout on long-lived (notebook) connections.
- Jupyter: `_repr_png_` on plots via export-to-bytes (later).
- A thin `kst.pyplot` matplotlib-like layer (later; replaces `pykstplot.py`).

Sketch:
```python
import kst

k = kst.connect()                          # discovery rules; connect("name"), connect(start=True)
ds = k.datasource("sim.dat")
print(ds.fields, ds.frame_count)
t  = ds.vector("t",      last=10_000)
gx = ds.vector("gyro_x", last=10_000)

p = k.plot(tab=0)
c = p.add_curve(t, gx, color="red", line_width=2, legend="gyro x")
p.y.log = True
p.y.range = (1e-3, 10)
p.x.label = "time (s)"

gx.values                                  # numpy snapshot
k["V3"]                                    # look up by handle
e = k.equation("[gyro_x]^2 + [gyro_y]^2", x=t)
fit = k.plugin("Linear Fit", x=t, y=gx)

with k.batch():
    ...

for ev in k.watch(gx, e).changes():
    new = gx.values_since(ev.frame)
```

### Rust
- Blocking API first (no tokio dependency). Async was "behind a feature flag, later"; left out of phase 6 (decided 2026-12-16): programs on an async runtime use `spawn_blocking`.
- Builders instead of keyword args; `kstrs::Error` enum mirrors protocol codes.
- v1: connect/start, streams, generic `object.*` calls, typed helpers for
  common types. Full typed API generated from `describe` later.

Sketch:
```rust
let k = kstrs::Client::connect()?;

let mut s = k.stream("sim1")
    .field("t", 1)
    .field("gyro_x", 10)
    .cache_limit(2 << 30)
    .open()?;
s.push(n_frames)
    .f64("t", &t)
    .f64("gyro_x", &gx)
    .send()?;

let p = k.plot().create()?;
let v = k.datasource("stream:sim1")?.vector("gyro_x").last(10_000).create()?;
p.add_curve(&tv, &v).color("red").create()?;
p.set("y_log", true)?;     // generic fallback
```

---

## Use Cases (the design must handle these)

### i) Image analysis viewer
Python analyses images and displays them in kst. The script starts kst,
displays/updates images, sets an initial plot range; the user has full control
of zooming afterwards.
```python
k = kst.connect("imgview", start=True)
m = k.editable_matrix(img, x0=0, y0=0, dx=0.1, dy=0.1)
p = k.plot()
im = p.add_image(m, palette="Grey", z_range="auto")
p.x.range = (10, 50); p.y.range = (0, 40)      # initial view only
for img in analysis():
    m.values = img                              # replace data; user's zoom kept
```
Needs: ranges stay put across data updates; in-place matrix replace incl.
size change; non-f64 pixel types; read back current view; (nice) image click
events; script exit leaves kst running; kst exit → `ConnectionClosed`.

### ii) Simulation output (Rust)
A Rust simulation produces timestreams, starts kst, and uses it for display,
including sample ranges and plot layouts.
```rust
let k = kstrs::Client::connect_or_start("sim")?;
let mut s = k.stream("sim1").field("t", 1).field("x", 10).open()?;
k.open_session("sim_layout.kst")?;   // layout designed in the GUI, refers to stream:sim1
loop { s.push(n).f64("t", &t).f64("x", &x).send()?; }
```
Needs: stream data source; fields before data; session-as-template with
stable data source names; data survives producer exit; reset on new run;
faster-than-real-time OK; time-based ranges (`frame_rate` or time field).

### iii) Alert system
Python connects to a running kst session displaying flight data over ssdb;
responds to events by changing tabs, sounding alarms, logging. Ideally started
automatically when the `.kst` session file is loaded.
```python
k = kst.connect()                          # $KST_SESSION when launched by kst
ds = k.datasource_for("flight.ssdb")
temp = ds.vector("TEMP_BATT", last=50, temporary=True)
lim  = k.equation_scalar("max([TEMP_BATT])", temporary=True)
for ev in k.watch(lim).changes():
    if lim.value > 45:
        k.tabs.current = "Power"
        k.notify("Battery over temperature", level="alarm")
        play_sound(); log.warning(...)     # Python side
```
Needs: session-launched scripts with trust prompt; `connect(file=...)`;
session-level events; temporary objects; `notify()`. Latency ~200 ms at 5 Hz
is fine.

### iv) Headless batch export
A cron/CI/batch script builds plots and writes PNG/PDF/SVG with no display.
```python
with kst.start(headless=True) as k:
    k.open_session("daily_report.kst")
    k.datasource("flight.ssdb").set_option("range", "last 24h")
    k.wait_for_data()
    k.export("report.pdf", tabs="all", size=(1600, 1200))
    png = k.export(format="png", tab="Power")   # bytes
```
Needs: headless private client-owned sessions; `wait_for_data()`; export to
bytes; export errors as errors.

### v) Selection back to analysis
The user selects a region in kst; Python fits it with something kst doesn't
have and draws the result back.
```python
k = kst.connect()

@k.action("Fit Lorentzian", on="curve")
def fit(ev):                                   # ev.curve, ev.plot, ev.x_range
    x, y = ev.curve.data(x_range=ev.x_range)   # trimmed in kst
    params, model = lorentz_fit(x, y)
    out = k.editable_vector(model, name="lorentz fit", replace=True)
    ev.plot.add_curve(ev.curve.x, out, color="black", replace=True)
    ev.plot.add_label(f"f0 = {params.f0:.3f} Hz", near=ev.x_range)

k.run_forever()
```
Needs: x-range selection tool (new GUI); client-registered context actions;
range-limited data fetch done in kst; `replace=True`.

(Jupyter notebooks are a secondary target, covered by the Python client's
async API, `reconnect()`, and later `_repr_png_`.)

---

## Requirements Checklist (beyond the core protocol)

1. Clear auto vs. fixed range rules; data updates never undo the user's zoom.
2. In-place replace of matrix/vector data incl. size change; non-f64 dtypes.
3. View events: plot/image clicks.
4. Streams: fields up front, data persists after disconnect, reset on new
   run, optional `frame_rate`, configurable cache limit, absolute frames.
5. Session-as-template with stable data source names.
6. Session-launched scripts: trust prompt, `$KST_SESSION`, lifetime tied to
   session.
7. `connect(file=...)`; loaded file in `session.info`.
8. Session-level and deletion events.
9. Temporary (client-owned) objects.
10. `notify()` in-kst messages.
11. Headless, client-owned, unlisted sessions.
12. `wait_for_data()`.
13. Export to bytes; export errors are errors.
14. x-range selection tool in the GUI.
15. Client-registered actions: context menus, toolbar, menu.
16. Range-limited data fetch done in kst.
17. `replace=True` (persistent, update-in-place).
18. Python: async API alongside blocking, background callbacks, `reconnect()`.

---

## Threading, Multiple Clients, Timeouts, Modal Dialogs

**Status (2026-12-05):** CONFIRMED — I/O thread (option A), multiple
clients, the scenario table and timeout defaults; progress notifications left
out for now; modal-dialog cleanup is a separate, non-blocking project.
modal-dialog policy (row 8) decided 2026-12-05 — see "Modal dialogs and
nested event loops" below.

### I/O thread (decided)
- **Option A (chosen):** a worker thread owns the `QLocalServer`/sockets and
  does framing, JSON parse/serialize, blob encode/decode, and writes.
  Parsed requests are handed to the GUI thread (queued
  `QMetaObject::invokeMethod`), executed there, and results handed back.
  No kst object is touched off the GUI thread. Estimated cost: a few hundred
  lines beyond a GUI-thread-only server.
- **Option B (rejected for now):** executing commands in the worker. View
  items are `QGraphicsItem`s (GUI-thread only); the object store and update
  cycle assume one thread. This is the future multi-threading project.
- Benefits of A:
  - The I/O thread answers `ping` while the GUI thread is blocked, so clients
    can tell busy from frozen. A GUI-thread timer updates a heartbeat
    timestamp that the I/O thread reports.
  - The GUI thread never blocks on a socket; per-connection output buffers
    live in the I/O thread.
  - Bulk data: GUI thread only copies values; encoding/writes happen off it.
  - The stream data source (new code) can accept appends from the I/O thread
    under its own lock, so streams keep flowing while the GUI is busy.
  - A request queue lets kst choose *when* commands run (see gate below).

### Multiple clients (decided: yes)
- Needed by the use cases (alert script + session control panel + fitting
  script + notebook at once).
- Per-connection state: subscriptions, actions, temporary objects, request
  queue.
- One executor on the GUI thread; round-robin across client queues so a busy
  client (e.g. a streaming producer) can't starve others.
- Consequence for timeouts: a request may wait behind another client's long
  one, so the status/ping reply reports what's running, for which client, for
  how long, and the caller's queue position.

### Constraint on future multithreaded updates (decided 2026-12-05)
Multithreading the data-object updates is a separate, future project. To keep
the IPC design valid, it must follow this rule:

**Updates compute in the background into private ("pending") buffers and are
committed by a swap on the GUI thread at the end of each cycle.** Drawing, the
IPC executor, and everything else on the GUI thread only ever see committed
data. (Rejected alternative: lock vectors while painting — the GUI would stall
on slow reads and could show a mix of old and new data.)

What this preserves / implies for the IPC:
- Commands still execute on the GUI thread; protocol and I/O-thread design
  unchanged.
- The notify-then-fetch consistency guarantee holds: the commit is on the GUI
  thread and fetches read committed data, so a fetch never spans an update.
  (With lock-while-painting it would break and fetches would need serial
  checks.)
- Change notifications are sent at commit (`objectsUpdated(serial)` as today).
- `wait_for_data()` waits for the background cycle plus its commit.
- The stream data source already takes appends off the GUI thread; it fits.
- New reason a write can wait: structural changes (dialog Apply, delete,
  `object.set`, replace data) happen only between cycles, so a write may wait
  for the running cycle to commit. Uses the existing "blocked = waiting"
  handling; ping status reports it. Normally milliseconds; a long read (e.g.
  big ssdb fetch) argues for letting a write cancel the in-flight cycle.
- Future option: if committed buffers are immutable, the I/O thread could
  serve data fetches directly, without the GUI thread.
- Fewer "kst busy" timeout cases, since the GUI thread is free more often.

Context from a quick look at the code (2026-12-05), for when that project
starts:
- Lock infrastructure exists: `KstRWLock` is thread-aware, re-entrant,
  writer-preferring; `Relation::writeLockInputsAndOutputs()` locks in address
  order. Data source opening already runs in a thread pool
  (`src/libkst/datasourcepreparation.cpp`).
- Painting reads vectors without locks (`Relation::paint` →
  `Curve::updatePaintObjects`), which is why the commit/swap model is needed.
- Every data source and plugin must be audited: no widgets or
  `processEvents()` (so nested-loop removal, step h, becomes a prerequisite),
  no unprotected global state (check the equation parser), and signals emitted
  during updates reviewed. Needs a ThreadSanitizer CI build.
- Suggested stages: (1) data source reads only in background threads, committed
  on the GUI thread — biggest win, medium effort; (2) whole update cycle in a
  background thread — large, mostly auditing; (3) parallel updates across the
  dependency graph.

### Failure scenarios
| # | Scenario | Detection | Client sees |
|---|---|---|---|
| 1 | kst crashes between requests | reader thread sees socket close | immediate `ConnectionClosed`, also delivered to event handlers |
| 2 | kst crashes mid-request | socket closes while waiting | `ConnectionClosed` + "request outcome unknown" |
| 3 | kst busy (GUI thread on long job) | ping answers; heartbeat stale | keep waiting by default; library logs "kst busy: file.open for 30 s" |
| 4 | GUI thread hung (deadlock/loop) | as 3 but never ends | `KstUnresponsive` only if caller set a limit |
| 5 | whole process frozen (SIGSTOP, debugger, swap) | ping unanswered | `KstUnresponsive` after a liveness deadline (~10 s) |
| 6 | kst quits normally | server sends `session.closing` first | `ConnectionClosed(reason="quit")`, distinct from crash (alert scripts should alarm on crash, not on quit) |
| 7 | client crashes/disconnects | kst I/O thread sees close | kst removes its subscriptions, actions, temporary objects; client-owned headless kst exits; a running request finishes, reply discarded |
| 8 | modal dialog open / nested event loop | interim execution gate (below) | writes wait while a modal edit dialog / data wizard is open (reads run; file/input/message dialogs block nothing); nothing runs in nested loops; blocked = waiting; ping reports why. Shrinks to nothing as nested loops are removed |
| 9 | client stops reading | its output buffer grows | notifications coalesce; replies buffered to a large limit, then kst drops the client and logs it |
| 10 | kst restarted under the same name | `hello` returns instance id (pid + start time) | `reconnect()` reports "new instance"; old handles/subscriptions gone |
| 11 | kst slow to start (`start=True`) | startup deadline (~30 s) | `StartupFailed` with kst's stderr |
| 12 | malformed / oversized frame | framing check, max frame size | protocol error reply, connection closed |
| 13 | caller's own deadline (`timeout=`) | client-side timer | `Timeout`; request may still run, late reply discarded by id; `cancel(id)` removes it if not started (running commands can't be cancelled) |

**Defaults (decided):** no overall request timeout (some calls are
legitimately long: `wait_for_data`, big ssdb opens). If a reply takes longer
than ~2 s the client pings every few seconds: crash → error at once; busy →
keep waiting and log; no ping answer → error after ~10 s. Per-call `timeout=`
for a hard limit (alert scripts likely use it).

### Modal dialogs and nested event loops (decided 2026-12-05)
Survey of `src/` (2026-12-04):

| Kind | Count | Notes |
|---|---|---|
| `QMessageBox` static calls | 19 | short-lived |
| `QFileDialog::get*` | 7 | short-lived |
| `QInputDialog::get*` | 3 | short-lived |
| modal edit dialogs via `exec()` | ~15 | e.g. "create new vector" from inside the curve dialog (`libkstapp/dialoglaunchergui.cpp`, selector widgets); can stay open long; parent waits for the result |
| `processEvents()` nested loops | 7 | 3 in `datasources/ascii/asciisource.cpp` during loading; also vectordialog, matrixdialog, datamanager, viewprimitivedialog |

**The real problem is nested event loops, not modality.** Script commands
queued to the GUI thread run *inside* any nested loop (`exec()`, static
dialog calls, `processEvents()`), i.e. in the middle of someone else's code.
A window-modal dialog without a nested loop (`dialog->open()` + `finished`
signal) is harmless to the IPC. Goal: **remove nested event loops**; keep
window-modality only where the UI wants it.

Separately, most edit dialogs are already **non-modal** (`show()`), so the
genuine conflict problem is a dialog whose object is changed or deleted
underneath it — already possible today via the data manager. That is handled
in the dialog (refresh, or warn on Apply), not by blocking scripts.

**Decision:** no per-dialog "claims" mechanism (it would be thrown away once
nested loops are gone). Instead:

**1. Interim execution gate (IPC phase 1, ~20 lines):**
- `activeModalWidget()` is a modal **edit dialog or the data wizard** → writes
  wait; reads run. Decided by the dialog's type, not by per-dialog claims.
- `activeModalWidget()` is a file / input / message dialog → nothing blocked.
- Inside a nested `processEvents()` (RAII guard at those sites) → nothing runs.
  Required, not cosmetic — but **not** because of deadlock (corrected
  2026-12-05): `KstRWLock` (`src/libkst/rwlock.cpp`) is re-entrant per thread,
  so a read command inside the loop would not deadlock. The real reasons:
  - the command would run in the middle of another operation (reentrancy);
  - if the outer code holds a read lock, a write command's `writeLock()` logs
    "tried to write lock … while holding a read lock" and **returns without
    locking**, so the write proceeds unprotected.
- The gate shrinks as dialogs are converted and is deleted at the end.

**2. Blocked = waiting, not failing** (a variant of scenario 3). A blocked
request has not started, so cancelling it is always clean.
- Default: wait; liveness pings succeed, so it never becomes
  `KstUnresponsive`.
- Ping status says what is blocking and for how long; the client library logs
  "waiting for user to close …" after a few seconds.
- `timeout=` → `Timeout`, and the request is removed from the queue.
- Per-call `if_blocked="fail"` → immediate `Blocked` error (data: the dialog),
  for scripts that prefer to skip. (Goes away with the gate.)
- Per-client order is kept: a blocked request holds that client's later
  requests; other clients continue.
- Notifications keep flowing while a request is blocked.

**3. Headless kst must never show a modal dialog** (nobody can close it):
error boxes become log + notification, questions take a default answer.

**4. Separate project: remove nested event loops** (runs in parallel with or
after the IPC work; not a prerequisite). Feasible; ~50 sites; mostly
mechanical. Order:

| Step | Kind | Change | Difficulty |
|---|---|---|---|
| a | error message boxes (most of the 19) | non-blocking notifications — **early, headless needs it** | easy |
| b | question boxes ("Delete these?", "Save changes?") | `open()` + signal for the answer | easy |
| c | file / input dialogs (7 + 3) | `open()` + `fileSelected` / `finished` | easy |
| d | other `processEvents()` (dialogs, data manager) | probably remove outright | easy |
| e | edit dialogs handle their object changing/deleting (refresh, or warn on Apply) | wanted before heavy use of `temporary` / `replace=True` | medium |
| f | "create new …" edit dialogs from selectors (~15) | non-modal; selector is told when the object is created instead of waiting | medium |
| g | dialogs in the middle of a load (`baddatasourcedialog`, data source config while opening a session) | collect problems and ask afterwards, or make loading resumable | hard |
| h | ascii loader `processEvents()` | threaded loading (future threading project) or loading in chunks driven from the event loop | hard |
| — | context menus, drag (`QMenu::exec`, `QDrag::exec`) | short-lived; may stay, or use `popup()` | low priority |

Add a CI check (grep for `exec()` on dialogs and static dialog calls) so new
nested loops don't creep back in.

**End state:** commands only ever run from the main event loop. The gate, the
`Blocked` error, `if_blocked`, and the dialog part of scenario 8 are removed;
only the conflict handling inside dialogs (step e) remains.

---

## Open Questions

- Exact JSON shapes: `describe` schema, event payloads, blob header format.
- How kst currently handles auto→fixed range on zoom (affects requirement 1).
- Does kst have any selection tool today (affects requirement 14)?
- Does the data source plugin manager accept a non-file path like
  `stream:sim1`?
- Testing: conformance suite run against headless kst in CI, exercised by
  both clients.
- Docs generated from `describe` plus hand-written guides.
- **Preliminary step (decided 2026-12-05):** before IPC phase 1, do the small
  de-modal project in `devel-docs/demodal_plan.md`: a non-interactive mode
  flag, removing every unprompted dialog (headless-critical), and converting
  the easy message boxes, file/input dialogs and `processEvents()` calls.
  This covers steps a–d of "remove nested event loops" above, plus a
  minimal non-interactive version of step g.
- **Phasing** — decided 2026-12-05; see "Phasing" section below.

---

## Phasing (decided 2026-12-05)

Principles:
- Each phase completes a use case end to end.
- **The spec is written first** (start of phase 1): framing, message shapes,
  error codes, `describe` format, binary attachment header. Server and both
  clients are built against it.
- **Minimal kstrs from phase 1** (connect + generic object calls), used in the
  conformance tests, so the protocol stays language-neutral. Rust streaming
  comes in phase 4.
- **Headless start in phase 1**, because CI needs it for the conformance
  tests (relies on phase 0).
- **The typed Python layer is generated from `describe` from phase 1.**
  Hand-written convenience wrappers (e.g. a matplotlib-like `pykst.pyplot`)
  are built on top of it later, if wanted.

| Phase | Contents | Completes use case | State |
|---|---|---|---|
| **0** | `devel-docs/demodal_plan.md`: non-interactive mode, unprompted dialogs removed, easy nested loops removed | headless / CLI export safe | done, merged 2026-12-05 |
| **1 Core** | spec; I/O thread, framing, JSON-RPC, `hello`, errors, discovery, security, interim gate; type registry + `describe`; generic object calls for data sources, primitives, data objects (equations, histograms, spectra), plots, curves; pykst core + generated typed layer; minimal kstrs; headless start; conformance tests in CI; **remove old ScriptServer, `*ScriptInterface` classes, `pyKst/`** | basic scripting: open data, build plots | done, merged 2026-12-10 |
| **1b Plugins** | generic plugins (inputs/outputs/params via `describe`), spectrograms; protocol `0.3`. A separate sub-phase so phase 1 can be tested internally first | — | merged 2026-12-10; event monitor left for phase 3, generated matrices skipped |
| **2 Data** | binary attachments + numpy I/O, editable vectors/matrices, images, in-place replace, export to file and to bytes (`wait_for_data()` moved to phase 1, decided 2026-12-05); old-kst detection via `--version` (decided 2026-12-10) | **i** image viewer, **iv** headless export | done, merged 2026-12-10 |
| **3 Live** | subscriptions, session events, temporary objects + `replace=True`, `notify()`, `connect(file=…)` | most of **iii** alerts (started by hand) | done, merged 2026-12-14 (protocol `0.4`); before the 3.3.0 release |
| **4 Streams** | stream data source, kstrs streaming API | **ii** simulation | done, merged 2026-12-15 (protocol `0.5`): `IPC:<name>` data sources, `stream.*`, kstrs and pykst streams; hand-tested |
| **5 Interaction** | view events, client actions (menus, toolbar), session-launched scripts with trust prompt; the selection tool is deferred (decided 2026-12-15): context-action events carry the plot's visible x range instead | **v** selection fitting, **iii** fully | done, merged 2026-12-16 (protocol `0.6`, `ipc_protocol.md` section 12): `action.*`, `view.clicked`/`view.range_changed`, `curve.data`, session scripts (trust per folder + command; *File → Session Scripts...*; `--run-session-scripts`); pykst and kstrs; hand-tested |
| **6 Rest** | view items (label, legend, box, circle, ellipse, line, arrow, picture, svg) with explicit parents, shared-axis boxes, the rest of the plot dialog's axis tab, ASCII and ssdb source options, the data-range menu; pykst asyncio (events and waits), `reconnect()`, `_repr_png_`, `pykst.pyplot`; kstrs `reconnect()`; zoom hooks instead of polling, `.kst` files with unknown elements; protocol `0.7`, `ipc_protocol.md` section 13 (scope agreed 2026-12-16). As built: data source options through a new optional plugin interface (`ScriptOptionsDataSourcePluginInterface`), so other plugins can add theirs; Lock Position to Data now right on log and reversed axes (GUI too); `data_source` also opens non-file sources (`ssdb://`); pyplot plots get a blank title; a tour notebook (`clients/python/examples/notebook`). Found in hand-tests: a new plot copied every axis setting of the first plot on its tab, zoom included; it now copies only the look (fonts, pens, grid, ticks), GUI too; a shared-axis box with `share_x`/`share_y` made before data arrived fixed the unshared axis; pyplot `errorbar` drew only the + side | — | merged 2026-12-17; hand-tested (ssdb options by the user from pykst, 2026-12-22) |

**Phase 2 as built (2026-12-10).** Decisions taken while specifying and
building it, beyond the plan above:
- Protocol bumped to `0.2`; during 0.x each minor version is incompatible with
  the others, so the clients from the same kst must be used.
- Matrix values travel as shape `[height, width]` with row 0 at the matrix's
  `y_min` (the bottom of a plot); kst stores them x-major internally.
- NumPy is a required pykst dependency; kstrs takes and returns slices of any
  numeric type.
- `session.export` renders tabs or a single view item (`item`), to a file or
  to bytes, in memory (never through a printer); a pdf of several tabs has one
  page per tab.
- Master was bumped to 3.2.90 so development builds are not mistaken for the
  3.2.1 release; clients treat any kst >= 3.2.90 as scriptable. `start()` checks
  `kst --version` once no socket has appeared after ~2 s.
- Hand-testing found and fixed the edit dialog of editable vectors (it now edits
  only the name).
- Known limit, accepted for now: replacing a 4000×4000 matrix stalls the GUI
  thread ~0.5 s per frame (conversion and the x-major transpose, then the image
  redraw); the threading work is the real fix.

**Phase 3 decisions (2026-12-14, by the user):**
- Release order: phase 3, then packaging, then kst 3.3.0 (see Releases).
- pykst's sync event API offers **both** styles, sharing one internal queue
  filled by the reader thread: a watcher that is an iterator
  (`for ev in w`), with `w.next(timeout=...)` and a non-blocking `w.poll()`
  (the events that have arrived, possibly none); and callbacks
  (`@k.on_change(obj)`, `@k.on("session.loaded")`) run on a pykst
  dispatcher thread, with `k.run_forever()`. asyncio stays in phase 6.
- De-modal step e (dialog conflicts): see `demodal_plan.md`, "Step e".
- Client API for phase 3 (section 10 of `ipc_protocol.md`). As built, it
  differs from this sketch in small ways: vector statistics are properties
  (`temp.max`), `DataVector.reader(new_only=)` gives the frame reader, and
  `conditions.sustained(cond, data, seconds=, time=)` (no client argument).
  kstrs: `watch`, `next_notification`, `poll_notifications`, `read_frames`,
  `create_with(CreateOptions)`, `notify_user`, `connect_file`. Sketch:

  ```python
  k = pykst.connect(file="flight.kst")
  ds = k.data_source("flight.ssdb")                 # the open one (existing)
  temp = k.data_vector(data_source=ds, field="TEMP_BATT", count_from_end=True,
                       num_frames=50, temporary=True)
  lim = temp.scalar("max")                          # slave scalars are ordinary scalars
  fit = k.editable_vector(model, name="lorentz fit", replace=True)

  w = k.watch(data=True, ui=True)                   # a Watcher: session.watch
  for ev in w:                                      # blocks; w.next(timeout=1.0); w.poll() -> list
      if ev.reset:                                  # generation changed: handles start over
          ...                                       # re-create the objects
      if ev.kind == "data":
          if lim.value > 45:                        # poll the values (k.get_many(...) batches)
              k.session.current_tab = "Power"
              k.notify("Battery over temperature", level="error")
          new = reader.read()                       # reader = temp.reader(): numpy array of the
                                                    # frames since the last read; reader.missed
      elif ev.kind == "ui":
          x0, x1 = plot.x_range                     # as shown, also when autoscaling
  w.close()

  while True:                                       # or no notifications at all: a timer
      check(); time.sleep(0.5)

  @k.on("data")                                     # callbacks, on a pykst dispatcher thread
  def check(ev): ...
  k.run_forever()                                   # until the connection closes or Ctrl-C

  over = pykst.conditions.sustained(k, cond=lambda i: i > 15,   # "for a time" conditions:
                                    data=i_rw, time=t, seconds=2.0)  # in pykst, over frame reads
  for episode in over.update(): ...
  ```

  Model (decided 2026-12-14, spec section 10): values are polled; two
  coarse notifications, `data.changed` and `ui.changed`, only say when
  polling is worthwhile (a script may use a timer instead); history lives in
  data vectors (read by frame) or counters that only grow. "Condition for a
  time" is a pykst helper, not a kst feature; a precise one in kst would be
  a filter plugin (later). Plot `x_range`/`y_range` read as shown, also when
  autoscaling. Temporary objects become permanent when a permanent object
  uses them. Notifications go to the status bar: orange for warnings, red
  for errors.

  Follow-up, not part of phase 3 (decided 2026-12-14): rework how kst
  shows its own errors, warnings and notices (status bar, log icon, Debug
  Dialog), built on phase 3's notification area. Done 2026-12-14: see
  `messages_plan.md`.

  Temporary objects also leave the session unmodified, and a data source
  only they read is not saved (section 10.4).

  kstrs (blocking, no reader thread): `watch(data, ui)`,
  `next_notification(timeout)`, `poll_notifications()`,
  `read_frames(handle, from_frame)`, `notify_user(message, level, timeout_ms)`,
  `CreateOptions { temporary, replace }` on its create calls, and
  `connect_file(path)`.

Alongside: de-modal steps e (edit dialogs cope with their object changing or
being deleted) and f ("create new …" dialogs non-modal) before phase 3; steps
g and h whenever, and before any threading work.

**Releases:** no kst release with the new IPC until phase 2 is done (phase 1
removes the old interface, so the first release must cover what pykst did).
After that, release every phase. **Order (decided 2026-12-10):** phase 1b
(plugins) first, then **kst 3.3.0** with pykst 3, then phase 3 (Live).
**Changed 2026-12-14:** phase 3 comes first, then packaging, then **kst
3.3.0**, which therefore includes live updates. The PyPI / crates.io / deb
packaging (deferred, see above) is settled before the 3.3.0 release, not
after it. **Changed again 2026-12-14:** pykst and kstrs are packaged only
once they are finished, after phase 6, and there is no kst release until
they are packaged. So the order is phases 4, 5, 6, then packaging, then
**kst 3.3.0**; no release between phases. The protocol stays at **0.x** ("may still
change") until it is declared final. **Declared final as `1.0` (2026-12-18)**
for kst 3.3.0; release steps for kst together with the clients in
`releasing_clients.md`.
