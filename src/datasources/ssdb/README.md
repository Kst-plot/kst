# SSDB datasource

Open `ssdb://host:port` (or `host:port`) in Kst, e.g. `ssdb://localhost:43234`.
Enter the address directly into the datasource field of the data wizard, New
Vector or Change File dialog (the file-browser button browses local files only).
The address may be a host name: every resolved address is tried, IPv6 and IPv4.

The datasource uses the database's subscriber protocol, built for
high-latency links. Live data is pushed by the server and history is fetched in
the background, newest first, under server-side flow control. Kst never waits
on the network: a vector reads only the local cache. Data not yet loaded is NaN
and fills in as it arrives.

## What it provides

- **Vectors:** each SSDB scalar time series. Each field has
  round(`rate` hint ÷ frame rate) samples per frame, at least 1. Values are
  zero-order hold: the latest sample at or before each grid time, NaN before a
  field's first sample.
- **Synthetic vectors:** `INDEX` (frame number) and `TIME` (Unix seconds at the
  frame boundary).
- **Matrices:** SSDB matrix streams as indexed Kst matrices. A matrix that
  follows the last frame is pushed live; a fixed frame is fetched on demand.
  No known matrix is 0×0.
- **Scalars:**
  - `FRAMES`;
  - `CONNECTED` (1/0);
  - `QUEUE_DELAY` (s, extra delay live data currently waits);
  - `LINK_RATE` (bit/s, estimated path bandwidth);
  - `THROUGHPUT` (bit/s now);
  - `RTT` (s).
- **Strings:** `FILE` (the address), and `STATUS` (connected / connecting /
  disconnected and why, and the live queueing delay; when live data doesn't
  fit the link, it says so). If the link can't carry the live data, thin the
  vectors ("read 1 sample per N frames" in the data range dialog), use fewer
  fields, or lower the frame rate.
- **Vector metadata:** units, quantity, rate and samples per frame.

Decimated vectors ("read 1 sample per N frames", with or without boxcar
averaging) are computed by the server: about one value per block crosses the
link. Boxcar blocks line up with Kst's own.

## Frames

Frame 0 is the Unix epoch. The frame rate is an exact number of millihertz; the
default is 5 Hz. The frame count is the number of frame boundaries at or before
the latest **sample timestamp** stored in the database, so displayed data lags
by up to one frame. Late-arriving samples are back-filled into frames already
shown.

**Choose a recent starting frame, or count from the end.** Reading from frame 0
would mean billions of frames. At 5 Hz, the frame for a Unix time t seconds is
about t × 5.

## Settings

The datasource configuration dialog sets:
- **Frame rate:** changing it reloads the source.
- **Cache budget (MB):** caps how much recent data is kept for live vectors.
  Applies on the next reload.

Both are saved per server address and in the Kst session. Old sessions'
`frameRateHz` is rounded to millihertz; their end-delay and repair-window
settings are ignored, since back-fill replaces them. The field list is cached
per address, so a session opened while the server is down still loads. Its
vectors fill in when the server appears.

**Reload** (Kst's "Reload all datasources") clears the cache and fetches the
field list again: fields added to the database since opening appear only after
a Reload.

## Connection behaviour

- **Live updates:** the source requests a Kst update whenever new data,
  back-fill or a status change arrives (the SSDB default, "file" update mode).
  For the smoothest live display, use a fast Kst update rate (e.g. 30 Hz).
- **Dropouts:** while disconnected, the frame count freezes and plots keep their
  data. Reconnection is automatic (0.5–5 s backoff), and the gap is fetched
  after reconnecting.
- **Network changes and resume:** a network change and resume from sleep
  (via logind, when Kst is built with Qt DBus) reconnect at once.
- **Different database:** reconnecting to a different database (a different
  database id) resets the source automatically; `STATUS` says why.
- **Data wizard:** it probes the server in the background within a 5 s budget.

## Server side (for sysadmins)

- **History reads:** run the database server with `--read-from-disk`. Without
  it, only about the last 60 s held in RAM can be loaded; older ranges show NaN
  with `STATUS` reachable.
- **ssh tunnels:** to Kst the database is a plain TCP connection. Use autossh
  with `ServerAliveInterval` / `ServerAliveCountMax`, so that a dead tunnel is
  replaced quickly. `STATUS` distinguishes "connection refused (database not
  running, or tunnel down?)" from "closed during handshake: database
  unreachable behind tunnel?" and "handshake timeout".
- **Database id:** keep the `ssdb_database_id` file with the data when moving
  or copying a database. A copy with the same id looks like the same database;
  a store recreated without it gets a new id, and clients reset.
- **Old servers:** an old database server (without the subscriber protocol)
  shows `STATUS` "protocol unsupported (old server?)". Upgrade the server.

## Building

Configure Kst with `SSDB_WORKSPACE_ROOT` pointing at the cmd-tlm workspace
that contains the `telemetry_c` crate; by default it looks for a sibling
`ss/cmd-tlm`. The build runs Cargo to build `libtelemetry_c.a`, and uses the
C header (`telemetry_c/c/flightapi.h`, `ssdb_*` functions) that it generates.

The datasource ABI is `com.kst.DataSourcePluginInterface/5`: rebuild Kst and
every datasource plugin together.

Tests: configure with `-DKST_BUILD_TESTS=ON` and run `ctest`.
`testssdbsource` runs the plugin end to end. It needs the `database` and
`ssdb-synth` binaries, which the build makes in the workspace along with the
plugin (`cargo build --release -p database -p ssdb-synth`, tests/ssdb/CMakeLists.txt).
