# SSDB datasource rewrite: summary

A summary of the design spec `ssdb_rewrite_for_latent_links.md` (same
directory), which is the authoritative document.

## The problem

Kst's SSDB datasource reads time-tagged, asynchronous samples from the SSDB
telemetry database and resamples them onto Kst's fixed frame grid. It's
correct, but unusable over long-distance links. Every operation is a blocking
request and reply on Kst's GUI thread:
- opening a source costs one round trip per field;
- every update costs several round trips;
- each plotted curve costs more round trips again.

At a 300 ms round trip (New Zealand to Texas), a 20-curve session takes 10–25 s
per update.

## High-level goals

1. **Low live latency:** new data appears after the one-way network delay plus
   one Kst update period, from the moment its frame exists. Changes to what's
   being sent (opening a vector) take one round trip plus one update period.
2. **Fast history loading:** history loads at the speed of the link or of the
   database's disk.
   - The link stays at least **95% full** during a load.
   - Live latency stays **under 1 s**: the target is under 500 ms on local,
     LAN and fast-internet links, and about 0.75–0.8 s on the very remote case.
   - Robustness takes priority over squeezing latency.
3. **Back-fill:** late-arriving data fills in frames already displayed.
4. **Graceful recovery:** from disconnects, sleep, network changes and server
   restarts.
5. **Works at 3 Mbit/s,** and keeps working, with reduced detail, on links too
   slow for the live data.
6. **Four use cases:** local; LAN or Wi-Fi; fast internet; very remote. Several
   Kst sessions per client and several databases per server are supported.

## What will change

### Architecture
- Kst's GUI thread **never touches the network**. A client library on its own
  threads owns the connection, a local cache, flow control and reconnection.
  The Kst plugin only reads local memory.
- **A new protocol** is added alongside the existing one, on the same port,
  selected by a new handshake option. Existing programs are unaffected.
- **Live data is pushed; history is pulled.** The client subscribes only to the
  fields its vectors and matrices actually use.

### Data semantics
- **One resampling rule:** a grid point shows the latest sample at or before it
  that the client knows about (zero-order hold), or NaN if none is known. That
  covers before a field first appears, while history loads, and ranges the
  server can't read. Zero is never used to stand for missing data.
- **Frames:**
  - frame 0 is the Unix epoch, and frame rates are exact integer millihertz;
  - the frame count comes from the latest **sample** timestamp;
  - grid times are computed in exact 128-bit integer arithmetic, shared by
    client and server.
- **Clocks:** sample timestamps are the only clock used for ordering. Machine
  clocks are used only to measure the link.
- **Ordering:** each field must reach the database in time order.

### Bandwidth
- **Native types:** samples travel in their stored type, with compact
  timestamps and lossless compression.
- **Thinning:** only samples that can be seen on the client's frame grid are
  sent, so bursts cost no more than the grid can show.
- **Decimated vectors** (skip, or boxcar averaging) are computed on the server
  as "virtual fields", one value per block. Boxcar means average the raw samples
  and line up exactly with Kst's own blocks.

### Flow control
- The window of unacknowledged history is computed directly from the history
  rate and the round trip: W = R<sub>h</sub> × (RTT<sub>min</sub> + 500 ms).
  That keeps the link full and limits extra live latency to about 500 ms, on
  any link.
- If live data alone doesn't fit the link, the server sends no history and
  **warns** (`STATUS`). Live data falls behind but arrives complete. The remedy
  is the user's: thin the vectors, use fewer fields, or lower the frame rate.
  (An automatic degraded mode was built, measured and removed on 2026-11-28:
  it couldn't tell reliably when to switch back.)

### Cache
- **Live window:** every subscribed field caches the same span: as long as the
  longest live plot, never less than 60 s, and capped by an MB budget. Older
  history is fetched, handed to Kst and dropped.
- **Matrices:** one held per Kst matrix object.

### Reliability
- **Detecting a dead link:** heartbeats, liveness tracked from any bytes
  received, a progress message from the client every second, immediate
  reconnect on network change or resume, and capped backoff with jitter.
- **Reconnect:** the client resumes and fills the gap. A database identity (a
  UUID file) triggers an automatic reset when the client reconnects to a
  different database.
- **ssh tunnels:** handled correctly, distinguishing "tunnel down" from
  "database unreachable behind the tunnel".
- **Status in Kst:** `STATUS` and `CONNECTED`, plus link scalars
  (`QUEUE_DELAY`, `LINK_RATE`, `THROUGHPUT`, `RTT`).

### Database server changes, some benefiting existing tools
- Gain/offset and rate changes start a new chunk. That fixes silently wrong
  calibration after a provider re-registers.
- New connections are no longer blocked by a stalled client.
- One dual-stack IPv4/IPv6 socket.
- A progress-based send timeout and dead-client detection.
- The server can return the sample just before a range.
- The database id file.

### Kst core changes
- Dirty-frame ranges that support several consumers.
- A single-call decimated read.
- File-mode updates driven by data arrival, without a file watcher.
- A progress hook.
- A fix for an existing bug in count-from-end skip alignment that affects every
  datasource.

### Testing
- Network-simulation profiles for the four use cases, with and without ssh.
- A synthetic database load matching the heaviest real session.
- A simple independent reference resampler.
- Scripted fault tests, a 24 h soak test, and manual remote tests.

## Out of scope, for later
Progress UI, vector streams, selectable frame origin, a shared client daemon,
staleness metadata, and moving existing apps to the new protocol.
