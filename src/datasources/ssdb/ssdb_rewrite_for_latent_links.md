
# SSDB datasource rewrite for high-latency links — specification

**Working on this project (for implementers; delete when done)**
> - Files in this directory, once they exist:
>   - `ssdb_rewrite_checks.md`: results of the preliminary checks (§14),
>     created by the first session;
>   - `ssdb_rewrite_plan.md`: the implementation plan, created by the
>     planning session;
>   - `ssdb_rewrite_progress.md`: the progress log, created once the plan has
>     been reviewed.
> - Before starting, read whichever of these exist. If none do, you are at the
>   start of the project.
> - Read only the spec sections your task cites.
> - If the spec is ambiguous or wrong, stop and ask. Don't improvise a design
>   decision.
> - At the end of a session, update the progress log, if it exists.

## 1. Background

Kst (`kst.kde.org`) reads timestreams from data sources in two contexts:

- **Historical reads**: long sections of data must load quickly.
- **Real-time plotting**: new data must appear with low latency as it is
  streamed into the database.

Kst indexes a data source by frame index or by time. Each field has a fixed
number of samples per frame (spf); samples are taken to be evenly spread across
the frame, with the first at the frame boundary. The SSDB database stores
time-tagged *asynchronous* samples, so the datasource must resample them onto
the fixed frame grid.

The existing datasource (`src/datasources/ssdb_old/`, kept unchanged as a
reference) is correct in concept but unusable on latent links: every operation
is a synchronous request/response on the Kst GUI thread. At ~300 ms RTT,
opening costs one round trip per field (~1000 RTT), each update costs 2 RTT
(already longer than a 200 ms update period), and each plotted field costs 2–4
RTT per update for tail re-reads. A 20-curve session takes 10–25 s per update.

Typical load: ~1000–1400 fields, mostly 5 Hz, a couple of dozen at 500 Hz and
about six at 1000 Hz. Heavy sessions use ~300 fields each (e.g. 276 and 306 of
1400).

## 2. Goals

1. **Live latency** of new data is bounded by the one-way network delay plus
   the Kst update period (`general/minimumupdateperiod`, default 200 ms),
   measured from the moment the frame containing the data becomes available
   (§5.2). On top of that there is an intrinsic lag of up to one frame period,
   because data is exposed a frame at a time.
2. **Latency of changes to what is pushed** (opening/closing vectors) is
   bounded by the RTT plus the update period.
3. **Loading of history** is limited by the link bandwidth or by the
   database's read rate; implementation should get as close to that limit as
   reasonable. **During a history load:**
   - the link (history + live) is at least **95% filled** (when the link, not
     the database, is the limit);
   - live latency stays **below 1.2 s** (p95, §12.3) when the link can carry
     the live data. Use cases 1–3 measured 0.3–0.8 s. On the very remote
     case 4 the expected figure is **about 1.0–1.2 s** (≈150 ms one-way +
     200 ms update period + 50 ms + 500 ms `Q_ALLOW` + chunk jitter; measured
     1.08–1.17 s). Lower is better, but not at the expense of robustness.
     Once the load finishes, live latency returns to goal 1.
4. **Late-arriving data** is back-filled into already-displayed frames,
   limited only by the vector length (subject to the cache window, §8). The
   exception is fields used only by fixed ranges that don't include the latest
   data: they aren't subscribed (§6), so late data there appears after *Reload*.
5. **Graceful behaviour** under disconnects, sleep, network changes and server
   restarts, with automatic recovery.
6. **Operates at 3 Mbit/s**. A user may not be able to load a full 300-field
   session at that rate, but live data must stay current and the data rate is
   kept down by reasonable means.

## 3. Use cases

| Case | Example | Approx. link |
|---|---|---|
| 1. Local | Kst and database on one machine, no ssh | no constraint |
| 2. LAN / Wi-Fi | database on a lightly-loaded LAN server | 2–10 ms RTT with jitter, ~200 Mbit/s |
| 3. Fast internet | New Jersey → Ontario, via ssh | ~25 ms RTT, ~100 Mbit/s |
| 4. Very remote | New Zealand → Texas, via ssh | ~300 ms RTT, 3 Mbit/s, some loss |

Also required:
- Several Kst sessions on one client machine; each connects independently.
- Several databases on one server, on different ports; each is a separate source.

## 4. Scope and constraints

**In scope**
- Rewrite of `src/datasources/ssdb/` (edit this copy; `ssdb_old/` stays as a
  reference and is not edited).
- `telemetry_c`: may be heavily modified (only SSDB uses it).
- `telemetry` crate and the database server: **new** methods and a new
  protocol may be added; existing programs (dirwriter, flight tools, current
  tests) must not break. The existing protocol stays.
- Kst core: may change (new optional datasource APIs). Existing datasources may
  change if required, but are not required to adopt the new APIs.
- New lossless compression crates may be added to `telemetry`.
  (`compress.rs` is for lossy payload-to-ground compression and is not used here.)
- Scalar fields and matrix fields, as in the old plugin.

**Out of scope (later projects)**
- Vector streams (structure 1) — needs Kst support; separate project.
- Selectable frame origin (frame 0 stays the Unix epoch).
- Progress UI in Kst (this project adds only the hook, §9 item 4).
- Per-field staleness metadata scalar (server latest time − field's last sample
  time), so labels can show when a held value is stale. May need Kst to refresh
  metadata scalars on every update.
- A shared local cache daemon across Kst sessions (design should not preclude it).
- Migrating existing apps to the new protocol.
- Security: handled by sysadmins with ssh port forwarding. To Kst, the
  database is a plain TCP connection.

## 5. Data semantics

### 5.1 Frames and time
- Frame 0 is the Unix epoch. Frame period = 1 / frame rate (configured; default 5 Hz).
- spf per field = round(nominal field rate / frame rate), minimum 1, fixed at open.
  The nominal rate is the source's **`rate` hint only**; if a field has no
  `rate` hint, spf = 1 (as the old plugin does). Measured rates
  (`avg_rate`, `inst_rate`) are not used. Over-hinting costs only client RAM and
  CPU (longer vectors of repeated ZOH values), not wire bandwidth (§7.3).
- The sample *k* of frame *f* is at time `f·P + k·P/spf`.
- **Grid times are whole nanoseconds**, computed by one shared function used
  by both server and client, with a single integer rounding:
  grid time = ⌊(f·spf + k) × 10¹² ÷ (frame rate in mHz × spf)⌋ ns.
  - The **frame rate is an exact integer number of millihertz** everywhere: in
    the config dialog (three decimals), in session files and on the wire
    (Hello, §7.2). There is no floating-point frame period. Existing session
    files and settings store the frame rate as a `double` in Hz; it is rounded
    to the nearest millihertz on load.
  - Intermediates are **128-bit integers** (`u128` in Rust, `unsigned
    __int128` in C++): at today's epoch *f* ≈ 9 × 10⁹ at 5 Hz, so for
    spf = 200 the numerator is ≈ 1.8 × 10²⁴, far beyond 64 bits.
  - Many frame periods aren't whole nanoseconds (3 Hz ≈ 333 333 333.3 ns), so
    without one shared rule the two sides could disagree by a nanosecond about
    where a boundary is. Contributors generate their own timestamps and may
    round differently, so at such rates a sample meant to be "on" a boundary
    can land 1 ns either side of it; this is accepted.
  - **Time-to-index conversions use the same function, inverted exactly:**
    the index for a time *t* is the largest index whose grid time is ≤ *t*
    (never ⌊*t* × rate⌋, which can disagree with the forward function by one
    at non-integer periods). This applies to the frame count (§5.2), "the
    first grid point at or after *t*" in thinning (§7.3) and decimation-block
    membership (§5.4). The shared module provides both directions.
- **Sample timestamps are the only ordering clock.** All ordering, indexing,
  resampling and frame counting use the sample's own timestamp (monotonic per
  source, but with arbitrary drift relative to any machine clock). Server and
  client clocks are used **only** for transport telemetry: bandwidth, queueing
  delay, RTT, timeouts (§7.4, §10.1). The two are never mixed.
- **Data faster than the hint:** plain ZOH applies: the last sample at or before
  each grid point wins, with no averaging within a grid interval. Only the
  source knows whether filtering is acceptable, so a source producing data
  faster than its declared rate must filter it itself.
- Synthetic vectors `INDEX` (frame number) and `TIME` (Unix seconds at the frame
  boundary), scalar `FRAMES` and string `FILE` behave as before.
- Frame rate (datasource) and Kst update rate (application setting) are
  separate concepts. The datasource works with whatever update period the user
  configures and never asks for a different one.

### 5.1a Clocks and rates

These are independent; keeping them distinct avoids confusion.

| Concept | Clock | Set by | What it does |
|---|---|---|---|
| **Frame rate** | data time | datasource config (default 5 Hz) | Defines the frame grid: `INDEX`, spf, frame count. Nothing to do with updates. |
| **Server send interval** | server wall clock | tunable constant (initial default: 20 ms, or update period ÷ 2 if smaller) | Each interval, the server sends one live batch **if there is anything new** (§7.2). |
| **Client network thread** | asynchronous | packet arrival | Decodes packets, updates cache and frame count, records dirty ranges, and requests a Kst update when something changed (§9). |
| **Kst update** | Kst | `general/minimumupdateperiod` and update mode | **Timer mode**: polls at the update period. **File mode** (SSDB default): triggered whenever a processed packet changed something. Both are limited by `UpdateManager`'s minimum period, which in file mode acts as a maximum update rate rather than a polling clock. |
| **Receipt interval** | client | update period ÷ 2 | Batches receipts for flow control (§7.4). |
| **Heartbeat** | server | fixed ~1 s period, sent whether or not other traffic is flowing | Keeps the link alive and carries link statistics. |

**Smoothest operation:** file mode with a fast Kst update rate (e.g. 30 Hz).
Updates then follow the data, each sees at most one new frame, and the jitter
between frame completion and display is at most one update period. With the
update rate equal to the frame rate, frames and updates beat (0 or 2 frames per
update at times), exactly as for other datasources, with the same remedy: raise
the update rate.

### 5.2 Frame count ("end of data")
- **Server latest time** = the **maximum sample timestamp** stored across all
  database streams. It is a sample time, never the server's clock (§5.1). (The
  existing `Request::LatestTime` returns arrival time; the new protocol does
  not use it.) It is recomputed from the stored data when the server starts.
- **The database is responsible for clean data.** A contributor whose clock
  runs ahead, or a corrupt timestamp, would push the frame count ahead; the
  datasource does not try to detect or repair this.
- **Frame count** = the number of frames whose boundary is ≤ latest:
  frames 0 … *f* exist, where *f* is the largest frame whose grid time
  (§5.1) is ≤ latest. In exact integer arithmetic,
  frame count = ⌈(latest + 1) × mHz ÷ 10¹²⌉. The last frame's boundary sample
  is therefore real data. Kst reads only the first sample of the last frame, so displayed data
  ends at the last boundary ≤ latest: an intrinsic lag of up to one frame
  period.
- The server includes its latest time in every live batch and heartbeat.
- There is **no end delay**: back-fill replaces it. The end-delay and
  repair-window settings are removed; their attributes in old session files are
  ignored on load.
- The frame count **never decreases** for the life of the source. It freezes
  while disconnected and never extrapolates. *Reload*, or an automatic reset
  when the database id changes (§10.1), resets it.

### 5.3 Resampling

**Interval convention (used everywhere in this spec):** every time interval is
half-open, (a, b]. A sample exactly on a grid point or boundary belongs to the
interval that **ends** there. This applies to the ZOH rule, thinning, history
requests and chunks, and the frame count. Boxcar mean blocks use the same form
shifted by 1 ns (§5.4), which makes them match Kst.

> The value at grid time *t* is the latest sample with timestamp ≤ *t* **that
> the client knows about** (zero-order hold, for every field type). If the
> client knows of none, the value is **NaN** (0×0 for matrices).

"Knows of none" covers both "no such sample exists" and "not loaded yet", and
both rightly give NaN. Zero is never produced as a stand-in for missing data.
Every case follows from the rule:

| Case | Value |
|---|---|
| Before the field's first appearance in the database | NaN |
| Between samples / gaps in a live field | ZOH |
| Live edge, data still in transit | ZOH, revised by back-fill |
| Outage gap before it's fetched | ZOH from the last received sample, revised by back-fill |
| History not yet loaded (initial load or range growth) | NaN, filled newest first |
| Range the server can't read (e.g. no `--read-from-disk`) | NaN: the server returns no samples |
| Late sample older than the cache window H (§8; the same for every field, at least the lateness tolerance) | dropped; the display keeps the older held value until Reload |
| Transport error | cached data kept; nothing is invented |

Consequences and supporting requirements:
- In steady state NaN appears only as a **leading block** (before a field exists,
  or before the server's readable range) and **transiently** while history loads.
  It never appears mid-stream, at the live edge, or during or after a dropout, so
  numerical labels hold their value through outages. `STATUS` / `CONNECTED`
  (§5.7) report the outage.
- **Each history chunk covers (*t*<sub>0</sub>, *t*<sub>1</sub>] and includes
  the latest sample ≤ *t*<sub>0</sub>** (if any), so adjacent chunks neither
  overlap nor leave a gap, every chunk resamples completely on arrival, and
  newest-first loading leaves no NaN streaks at chunk boundaries.
- When a chunk has no preceding sample, it states **why**: "none exists" (the
  field had no earlier data) or "not readable" (the server can't read further
  back, e.g. no `--read-from-disk`, RAM chunks pruned, or beyond the server's
  lookback depth). The value is NaN either way, but only "none exists" means
  the field truly starts there. No separate "first-sample time" is needed from
  the server.
- **The subscribe reply includes each field's latest sample**, so the live edge
  shows a held value within one RTT. NaN appears only to the left, where history
  is still loading.
- **Back-fill**: when samples arrive whose timestamps fall within frames already
  exposed, the affected frames (from the new sample's time up to the next known
  sample) are re-resampled and reported dirty to Kst (§9 item 1).
- **Identical timestamps:** a sample whose timestamp equals one already known
  replaces it ("last stored wins"). The server applies the same rule and sends
  only the winning sample.
- **Requirement: each field's data arrives in time order.** The new protocol
  assumes the database provides each field's samples in sample-timestamp
  order. Nothing enforces this today, but the database only works correctly
  when contributors do it (it stores samples in arrival order and finds them by
  time), so the datasource doesn't sort or repair. Different fields may still
  arrive late **relative to each other**; that is ordinary back-fill.
  - **Client guard:** in **live push**, a sample older than that field's newest
    pushed sample is ignored and counted in a diagnostic counter. History
    chunks are exempt, since they legitimately bring older data. (The server
    may also count violations, with one comparison per write.)
- Late samples older than the cache window H are dropped and counted in a
  debug counter. H is never less than the **lateness tolerance** (§8), so this
  only happens for data later than that tolerance.
- No hold limit: a field that stops being written is held at its last value
  indefinitely. A hold limit would bring back mid-stream NaNs. (A per-field
  staleness metadata scalar is a possible future project, §4.)
- The datasource does not work around the server's `--read-from-disk` setting.

### 5.4 Decimated reads (skip / boxcar): virtual fields

A decimated vector (Kst's "read 1 sample per N frames", with or without boxcar
averaging) is served as a **virtual field**: (field, skip *N*, point | mean,
**phase**). The phase is *f*<sub>0</sub> mod *N*. With the Kst alignment fix
(§9 item 9), count-from-end vectors always have phase 0; fixed-range and
read-to-end vectors with the same *N* can need different blocks. Two vectors
share a virtual field only if all four match. The server produces **one value
per output sample**, each placed by a time tag. The
client handles a virtual field **exactly like a normal field at one sample per
frame**, with frames *N* times longer: the same §5.3 ZOH rule, the same cache,
back-fill, dirty ranges and thinning. There is no special case on the client.

b<sub>i</sub> is output sample *i*'s grid point (frame *f*<sub>0</sub> + *i·N*).

- **Point (skip without averaging):** the value is the latest raw sample ≤
  b<sub>i</sub>, and it **carries that sample's own timestamp**. This is thinning
  on the coarser grid, and matches Kst's own skip (the sample at the start of
  frame *i*).
- **Mean (boxcar):** the **plain average of the raw samples whose timestamps fall
  in (b<sub>i</sub> − 1 ns, b<sub>i+1</sub> − 1 ns]**, with no resampling onto
  the spf grid first. Since timestamps are whole nanoseconds this is exactly
  [b<sub>i</sub>, b<sub>i+1</sub>): a sample on b<sub>i</sub> is included and
  one on b<sub>i+1</sub> belongs to the next block, as in Kst. The 1 ns shift
  matters: evenly generated data often has samples exactly on frame
  boundaries. As in Kst's own boxcar, the average over the block *starting* at
  b<sub>i</sub> belongs to output *i*, and Kst only reads output *i* once the
  block's frames exist.
  - A mean is identified by its **block** (it carries no sample timestamp); the
    client places it at b<sub>i</sub>, so the normal ZOH rule (latest tag ≤ grid
    point) puts it at output *i*.
  - NaN samples are ignored; a block is NaN only if all its samples are NaN.
  - A block with **no samples** has no mean: the server sends nothing for it,
    and the client holds the previous block's mean (ZOH).
  - Every sample counts equally, so a burst inside a block weighs more than a
    sparse stretch. This is intentional: it is closer to what a user wants than a
    time-weighted average.
  - Before the field's first appearance no value is known, so NaN (§5.3).

**When the server sends a virtual-field value (live push).** The aim is about
one value per field per block on the wire, a reduction of spf × *N* against the
raw stream.
- **Partial blocks are never sent.** Kst only reads a decimated output once all
  of that block's frames exist: `DataVector`'s skip loop does this for
  fixed-range and read-to-end vectors, and the §9 item 9 alignment fix makes it
  true for count-from-end vectors too. A partial mean would never be
  displayed.
- **Send on the field's own next sample:** each field's data arrives in time
  order (§5.3), so once the server has a sample of *that field* after the
  block, the block is final for that field and is never revised.
  - **Mean:** block *i* is sent when the first sample of that field **at or
    after** b<sub>i+1</sub> arrives at the server (with the 1 ns shift, a
    sample exactly on b<sub>i+1</sub> already belongs to block *i* + 1).
  - **Point:** the value for b<sub>i</sub> is sent when the first sample of that
    field after b<sub>i</sub> arrives.
- **No timeout.** After a dropout, the last block before the gap is sent when the
  field resumes. A field that stops permanently never has its last block pushed
  during the session; it appears after a Reload (history reads include the final
  block; see below). Meanwhile the client shows the previous block's value (ZOH),
  and the real value back-fills when it arrives.
- **History reads** of virtual fields are computed from stored data and include
  every block with samples up to the request end, including the final one.
- Raw (non-decimated) fields keep the normal live-push rule (§7.2–7.3) for
  latency; only decimated vectors wait for the field's next sample, because Kst
  reads them only once their block is complete anyway.
- **Remaining differences** from Kst's own boxcar (used by other datasources):
  it averages raw samples rather than resampled grid values (identical for
  evenly sampled data, which every other datasource has), and it ignores NaN.
  Block alignment and boundaries match Kst exactly once Kst's count-from-end
  skip alignment is fixed (§9 item 9).
- Live decimated vectors (count-from-end and read-to-end) are subscribed as
  virtual fields; older ranges are fetched as virtual-field history. Both use
  the same format.

### 5.5 Matrices
- The §5.3 rule applies with 0×0 in place of NaN: 0×0 when no earlier matrix
  sample is known (before first appearance, or not yet loaded), otherwise ZOH at
  the frame boundary, with back-fill as for scalars.
- In Kst a `DataMatrix` holds **one matrix at a time**; there are no arrays of
  matrices. So for each `DataMatrix` the client holds **one matrix**: the latest
  matrix at or before the frame it currently shows (which is, by ZOH, the
  matrix for that frame). Matrices are **not** part of the cache's time window
  (§8).
- **A `DataMatrix` following the live edge** (last frame): subscribed to live
  push. One rule for every arriving matrix: the shown matrix is the latest
  with timestamp ≤ the shown frame's boundary. A matrix newer than that
  boundary belongs to a frame that isn't exposed yet, so it is held
  **pending** until its frame is exposed, then shown.
- **A `DataMatrix` showing a fixed earlier frame**: that one matrix is fetched as
  a history request, and the field is **not** subscribed to live push for it.
  Changing the frame fetches the new one on demand.
- Grid-visible thinning (§7.3) applies with one grid point per frame. In
  addition, live matrices are sent at most **once per Kst update period** to a
  client following the live edge, since a matrix replaced before the next update
  is never displayed. At the default 5 Hz frames and 200 ms updates this is the
  same as once per frame.
- The no-network-on-GUI-thread rule (§9) applies: a matrix frame not yet loaded
  is reported as 0×0 until it arrives, then marked dirty.

### 5.6 Field list
- Fields are discovered at open. Fields that appear later need a *Reload*
  (Kst's "Reload all datasources" button). Fields that disappear stop updating.
- Vector-structure fields (out of scope, §4) are left out of the field list.

### 5.7 Status primitives (new)
- String `STATUS`: connected / connecting / disconnected, plus the last error and,
  when relevant, the live queueing delay and the overload warning (§7.6).
- Scalar `CONNECTED`: 1 or 0.
- **Link scalars** (updated each Kst update, so a label shows them live):

  | Scalar | Meaning | Source |
  |---|---|---|
  | `QUEUE_DELAY` | extra delay live data currently waits, s | server: latest tiny-message RTT − RTT<sub>min</sub> (§7.4), via heartbeat |
  | `LINK_RATE` | estimated path bandwidth, bit/s | server's delivery-rate estimate, via heartbeat |
  | `THROUGHPUT` | bits actually arriving now, bit/s | client: received bytes per second |
  | `RTT` | round-trip time, s | server: RTT<sub>min</sub> from tiny messages only (receipt arrival − send time − client hold time; chunks would include their transmission time), via heartbeat |

  One-way latency is deliberately not exposed: without synchronised clocks it
  has no meaningful absolute value. `LINK_RATE` is a real estimate only while
  the link was the bottleneck (e.g. during a history load); otherwise it holds
  the last measured value. `THROUGHPUT` is the "what is happening now" figure.
  While disconnected, all four hold their last values (and `CONNECTED` is 0).

## 6. Architecture

```
Kst GUI thread                         client network thread(s)        server
-----------------                      ------------------------        ------
UpdateManager → SsdbSource  ──reads──▶  local cache + staging  ◀──live push──  new protocol
   readVector / readMatrix   (memory    (telemetry client lib)  ──history──▶   handler in
   dirty ranges, status       only)                             ◀─chunks────   database
```

- **All network I/O is off the GUI thread.** `internalDataSourceUpdate`,
  `readVector`, `readMatrix` and the dirty-range calls only read local memory.
  The SSDB part of one Kst update takes < 10 ms.
- The client library (in `telemetry` + `telemetry_c`) owns the connection,
  threads, cache, receipts and reconnection. The server owns flow control and
  the overload warning (§7.4, §7.6). The Kst plugin is a thin adapter.
  The library API is shaped so it could later move into a shared daemon.
- **Subscription scope**: each source subscribes to live push only for the
  fields (or virtual fields, §5.4) used by vectors and matrices that **can show
  new data**: count-from-end vectors, read-to-end vectors, fixed ranges that
  include the latest data, and matrices following the live edge. It subscribes and unsubscribes as they
  are created, changed and destroyed (including by *Purge*).
  - Fields used **only** by fixed ranges that don't include the latest data, or
    by matrices showing a fixed frame, are **not** subscribed: they are fetched as
    history only. (Late data arriving inside such a range is not delivered until
    Reload; this should be rare.)
  - Two vectors of one field with the same decimation (for virtual fields:
    the same *N*, point/mean and phase, §5.4) share one subscription and one
    cache entry.
- One connection per Kst source. A database on another port is another source.

## 7. Wire protocol

### 7.1 Coexistence
- The new protocol is selected by a new `Registration` variant on the **existing
  port** (e.g. `Registration::Subscriber { version, name }`). Existing clients
  never send it and are unaffected.
- Adding a variant at the end of `Registration` is wire-compatible: the
  serializer is postcard, which encodes the variant as a varint index (checked
  in review).
- The handshake carries a protocol version so later changes can be negotiated.
- **A new client against an old server:** the old server can't decode the new
  variant, logs an error and drops the socket. To report this correctly rather
  than as "database unreachable behind tunnel", a client whose connection is
  closed during the new handshake retries once with the existing
  `Registration::Consumer` plus a `LatestTime` request. If that works, `STATUS`
  reports "protocol unsupported (old server?)".

### 7.2 Messages (requirements; wire details left to implementation)

Client → server
- **Hello / registration** with name, version, the client's **frame rate**
  (as an exact integer number of **millihertz**, which matches the config
  dialog's three decimals and is what the shared grid function uses, §5.1) and
  its **Kst update period**. The server needs the update period for the send
  interval and the matrix send rate (§5.1a, §5.5). The server's reply carries
  the **database id** and readable data-directory path (§10.1).
- **Update period changed**: sent when the user changes
  `general/minimumupdateperiod`. The server recomputes the send interval and
  the matrix send rate from its next decision onwards; flow-control state is
  kept. (The receipt interval is the client's own and changes on the client.)
- **FieldList + Subscribe**, batched: an opening costs a small, fixed number of
  round trips regardless of field count.
- **Subscribe / Unsubscribe** (fields by name, structure, and **decimation
  mode**: none, or skip *N* point / mean with phase, §5.4). Subscribe carries
  spf per field (the frame rate is in Hello), so the server can thin samples
  (§7.3) and form decimation blocks. The reply gives a **compact token**,
  metadata and **the field's latest value** (if any) for each subscription:
  for a raw field or a point virtual field, the latest raw sample; for a mean
  virtual field, the mean of the latest **complete** block. Data packets identify fields by this compact token, never by name;
  its exact form is left to implementation.
- **History request**: id, field(s), time range (*t*<sub>0</sub>,
  *t*<sub>1</sub>], **spf per field**, and mode: raw samples, or a virtual field
  (skip *N*, point / mean, phase, §5.4). It is self-contained, so fields that
  are history-only (not subscribed, §6) have the grid too. **Raw history is
  thinned** to grid-visible samples exactly like live data (§7.3).
  **All fields of one request share one decimation mode** (none, or the same
  skip *N*, point/mean and phase), so one set of chunk boundaries suits every
  field; the client groups fields accordingly. For virtual fields the server
  aligns chunk boundaries (and the request start) to block boundaries − 1 ns,
  so no block is split.
- **Trim request**: moves the start of an open history request later. The
  client sends it as count-from-end windows slide, so data that has already
  scrolled out of every vector isn't fetched.
- **Receipt** (§7.4): message ids received and, for each, its **hold time**
  (how long the client held it before sending the receipt; a duration on the
  client's clock, so the server can compute round trips on its own clock).
  Batched: one receipt per receipt interval (default update period ÷ 2, on the
  client). A **history chunk's receipt is sent immediately** when the chunk has
  fully arrived, not held for the next batch. Receipts and progress messages
  together guarantee at least one client message per second, which the server uses for dead-client detection (§7.5).
- **Progress** (liveness): if the client has sent nothing else for ~1 s, it
  sends a tiny "bytes received so far" message, even in the middle of
  receiving a large message, so the server knows a slow but healthy client is
  still there (§7.5).
- **Cancel** history request(s).

Server → client
- **Live batch**: message id, server latest time
  (the maximum sample timestamp, §5.2), and new grid-visible samples for those subscribed fields that
  have any (fields with nothing new are omitted).
  - **Send rule:** at the end of each **server send interval** (§5.1a), the
    server sends one batch **if there is anything new for this client**: new
    grid-visible samples (including late ones), **or** its latest time having
    crossed one of this client's frame boundaries since the last batch. The
    second condition makes frame advances arrive promptly even when this
    client's own fields are quiet; such a batch may carry no samples.
  - Sending on a wall-clock interval rather than at data-time frame boundaries
    keeps late data flowing even when nothing new arrives on time.
- **Heartbeat**: message id, server latest time,
  and **link statistics**: queueing delay, link-rate estimate, RTT and the
  overload flag (for `STATUS` and the link scalars, §5.7; overload, §7.6). Sent on a **fixed ~1 s period**,
  whether or not other traffic is flowing, so the statistics stay current.
- **History chunk**: message id, request id,
  sequence number, final flag, data covering (*t*<sub>0</sub>, *t*<sub>1</sub>],
  and **the latest sample ≤ *t*<sub>0</sub>**, or a flag saying "none exists"
  or "not readable" (§5.3). Chunks for a request are sent **newest first**.
  Virtual-field chunks carry block values in the same format (§5.4).
- **Errors** with explicit status, distinct from "no data".

### 7.3 Payload content and encoding

**Grid-visible thinning.** Live and raw-history data carry only the samples
visible on the client's frame grid. A sample at time *t* is sent if **no other
sample has a timestamp in (*t*, *g*]**, where *g* is the first grid point **at
or after** *t* (§5.3 interval convention). If several samples share the
winning timestamp, only the last stored is sent (§5.3).
- Lossless for display: the client resamples exactly as it would from the full
  data.
- Wire cost per field = min(actual rate, spf × frame rate). Bursts faster than
  the `rate` hint are capped automatically; slow fields cost only their real
  samples.
- The **thinning decision** is stateless: the server applies the rule against
  everything it has stored, and late samples are handled by the same rule.
  **Live push** does need state for each subscription (§7.5): an **arrival
  cursor** (a per-field write sequence number, incremented for every stored
  sample, so "new since the last batch" is well defined), the decimation
  blocks finished since the last batch, and the frame-boundary condition.
- Live push may hold samples until the grid point after them has passed, to
  avoid sending samples that are about to be superseded. This adds at most one
  grid spacing (P/spf) to back-fill revisions of frames already shown with ZOH.
  An occasional superseded sample sent early is harmless.

**Native types, metadata and calibration.**
- Values travel in their **native type**. The database's types are u8, u16, f32
  and f64 (`StructureValues` in `telemetry/src/interface.rs`); there are no 64-bit
  integers, so conversion to f64 on the client is always lossless.
- **The client applies gain and offset** from the field metadata when converting
  to f64, as the existing consumer's `decode_gain_off` does. The server sends raw
  counts.
- **Metadata can change within a range** (a field re-registered with new
  metadata, e.g. new gain/offset or type). Live batches and history chunks carry
  (metadata, values) runs, as the existing `ResponseData` does, and the client
  applies the right metadata to each run.
- **Server fix required:** today the server's metadata identity ignores
  `gain_off` and `rate` (per review: `MetaData`'s `Hash`/`PartialEq` in
  `timed.rs`), so a re-registration that changes only gain/offset or the rate
  hint doesn't start a new chunk, and later samples are stored under the old
  metadata and decoded wrongly by every consumer. Gain and offset can change
  in practice (e.g. a field's downlink quantisation range changes). The server
  must include `gain_off` and `rate` in metadata identity for chunk splitting
  (e.g. comparing their bit patterns), so any change starts a new chunk with
  the new metadata (§13).

**Encoding.**
- Raw samples in their native type (not converted to f64).
- Timestamps: Gorilla-style delta-of-delta, zigzag varint.
- Values: byte-shuffled.
- Each block compressed with a lossless general-purpose compressor
  (candidates: zstd, lz4).
- **Lossless.** The exact encoding is chosen by benchmark (§12).
- Decimated **means** are identified by block index and carry no timestamps;
  decimated **point** values carry their source sample's timestamp (§5.4).

### 7.4 Flow control: receipts, server-owned window

**Why it is needed.** A `send` succeeds as soon as bytes enter a buffer: the
server's socket, the loopback to sshd, sshd's channel window. Without flow
control the server would fill several MB of buffers with history, and live data
would queue behind them for 10–30 s. Only the receiver knows what has actually
arrived.

**Mechanism.**
- Live data is pushed and is always sent before history: the server's send loop
  writes pending live data first, then the next history chunk.
- The client returns **receipts**: for each server message, its id and hold
  time. Receipts are batched to one per **receipt
  interval** (default update period ÷ 2), except that each **history chunk is
  receipted immediately** on full arrival. Otherwise the server would wait up
  to a receipt interval before it could send more history, and the window
  could not keep the link full.
- The server owns the **window** *W*: a hard cap on **unacknowledged history
  bytes** (sent but not yet receipted). It sends the next history chunk only if
  it fits within *W*. A client that stalls stops receipting, so history stops by
  itself.
- History for different vectors is not prioritised (users purge unused
  vectors); the scheduler goes round-robin over open requests, newest first
  within each. Requests are cancellable when a vector closes or its range
  changes, and trimmed as count-from-end windows slide (§7.2).

**Window size.** The server computes *W* from measurements made on its own
clock, so no clock offset, drift handling or probing is needed:

  **W = clamp(R<sub>h</sub> × (RTT<sub>min</sub> + `Q_ALLOW`), `W_MIN`, `W_MAX`)**

- **R<sub>h</sub>, history delivery rate:** receipted **history** bytes per
  second, measured over ~0.5 s and lightly smoothed. The window caps only
  history, so it is sized from history's own rate; using the total rate would
  let history queue far more than `Q_ALLOW` whenever live data takes a large
  share of the link (about 0.9 s at a 50% live share on the NZ link).
- **R, total delivery rate:** all receipted bytes, live and history, per
  second. It is used for `LINK_RATE`.
- **RTT<sub>min</sub>:** the smallest round trip seen for **tiny messages only**
  (live batches, heartbeats): receipt arrival − send time − the client's hold
  time. A history chunk's round trip includes its own transmission time, so
  chunks are never used.
  - It is the **minimum since connect and is never reset** during a
    connection. It follows a shorter path immediately. In particular the §7.6
    history gate does **not** touch it, so a standing live queue stays
    visible.
  - **History starts only after one tiny-message round trip has been
    measured** (the server sends a heartbeat at once on connect and waits for
    its receipt), so the first estimate never includes queueing caused by
    history. This delays the first history chunk by one RTT.
- **`Q_ALLOW`** (default 500 ms, tunable): how much queueing history may add in
  front of live data during a load. Raised from 300 ms on 2026-11-27: on case 4
  (3 Mbit/s, 300 ms RTT), 300/500/800 ms filled 93/95/97% of the iperf3 rate,
  with load times of 67.6/63.8/62.1 s and live latency p95 during the load of
  0.71/1.08/1.51 s. Loading history fast matters more than the extra 0.4 s.
- *W* is recomputed with each new R<sub>h</sub>, about every 0.5 s.
- **Start of a load:** before R<sub>h</sub> has been measured it is seeded as
  starting window ÷ RTT<sub>min</sub> (start window = 64 kB). The seed only
  sizes the first chunks, and those are capped at start window ÷ 8 (8 kB). The
  seed is applied once RTT<sub>min</sub> is known, and *W* starts at the start
  window. The **first measurement replaces the seed**; it is not averaged with
  it.
  - Measured on the 0.3 Mbit/s netem profile (2026-11-27). The earlier rule
    (256 kB start window, seeded chunks of ≈ 83 kB at 300 ms RTT, the seed
    averaged into R<sub>h</sub>) queued ≈ 7 s. A single 83 kB receipt in a
    0.5 s window also read as ≈ 160 kB/s, so *W* stayed several seconds deep
    and every load tripped the (since removed) §7.6 degraded-mode path. With the current rule the
    start transient is ≈ 1–2 s of queue on that link, and fast links still
    reach full rate within about a second.

**Why it works.**
- **Filling the link:** while *W* is smaller than the link needs, the window is
  the limit, so R<sub>h</sub> ≈ *W* ÷ RTT and the formula gives a window
  (RTT + `Q_ALLOW`) ÷ RTT times larger: about 2.7× per update at 300 ms RTT,
  almost immediately on a LAN. The factor is always above 1, so the window grows
  until the link is full at **any** RTT. (A rule without the RTT term,
  *W* = R × `Q_ALLOW`, would shrink the window to `W_MIN` whenever the RTT
  exceeded `Q_ALLOW`.)
- **Bounded queueing, whatever the live share:** once the link is the limit,
  history moves at R<sub>h</sub> = link rate − live rate. By the usual
  in-flight argument, history in the network is R<sub>h</sub> × (RTT + *q*);
  setting that equal to *W* gives *q* ≈ `Q_ALLOW`. Live data therefore waits
  about `Q_ALLOW` on every link.
- **Adapting:** if the link slows, R<sub>h</sub> falls and *W* follows; if it
  speeds up, R<sub>h</sub> rises and *W* follows. If the server's disk is the
  bottleneck, R<sub>h</sub> is the disk rate and little is queued.
- **Requirement:** a chunk counts against *W* from when it is sent until its
  receipt arrives, which includes its own transmission time. A full link
  therefore needs *W* ≥ bandwidth × RTT + **two** chunks, i.e. bandwidth ×
  `Q_ALLOW` ≥ 2 chunks. With chunks of 100 ms of rate and a **4 kB** floor
  (*Chunks* below), this holds down to links of about 0.2 Mbit/s. (An 8 kB
  floor fails below ≈ 0.43 Mbit/s; found by flow simulation, decided
  2026-11-27.)
- **Known limitation:** if the path gets longer during a connection,
  RTT<sub>min</sub> stays too low and *W* comes out slightly small. The link
  still fills unless the path grew by more than `Q_ALLOW` minus one chunk time;
  a reconnect resets it. (A windowed minimum is deliberately not used: during a
  long load the queue is never empty, so it would absorb the queue and let
  latency creep.)
- *W* is clamped to [`W_MIN` = the minimum chunk size (4 kB, see *Chunks*
  below), `W_MAX` = 16 MB]. `W_MIN` equals the minimum chunk size because a
  chunk is only sent if it fits within *W*: a smaller window would stall
  history completely. Start value = 64 kB.
- **Queueing delay** *q* = the latest tiny-message RTT − RTT<sub>min</sub>. It is
  used for the history gate and the overload warning (§7.6) and reported as
  `QUEUE_DELAY`.
- The server reports *q*, R and RTT<sub>min</sub> to the client in heartbeats,
  for `STATUS` and the link scalars (§5.7).

**Example, NZ link (3 Mbit/s ≈ 375 kB/s, 300 ms RTT), no live traffic:** after
one round trip, a load starts with *W* = 64 kB, about half the ~112 kB in
flight. The first update measures R<sub>h</sub> ≈ 64 kB ÷ 0.3 s ≈ 210 kB/s and
gives *W* ≈ 128 kB, enough to fill the link. The next gives
*W* = 375 kB/s × (0.3 + 0.3) s ≈ 225 kB: ~112 kB in flight and ~113 kB
queued, about 300 ms of extra latency for live data, while the link stays full.
With live data using half the link, R<sub>h</sub> ≈ 188 kB/s and
*W* ≈ 113 kB, and the extra latency is still about 300 ms. When the load ends,
the queue drains and live latency returns to the minimum.

**Chunks.** chunk size = clamp(R<sub>h</sub> × 100 ms, 4 kB, 4 MB), and never
larger than the space left in *W*. The server aims at the size using the recent
compression ratio.
- The floor (4 kB, tunable) only takes effect when history flows at under
  ~40 kB/s, i.e. on slow links or with a slow server disk. Either way, history
  is sent as **at most about 10 chunks per second** once R<sub>h</sub> is known,
  so a small floor never floods the link or the CPU on fast links.
- Because the server learns of a chunk only when it is fully receipted, a full
  link needs *W* ≥ bandwidth × RTT + two chunks (see *Requirement* above), and
  live data's queueing delay varies by up to chunk size ÷ bandwidth (≈11 ms at
  the 4 kB floor on
  3 Mbit/s, ≈100 ms for chunks set by the rate rule). `Q_ALLOW` covers both.
- **Streaming compression per history request:** each request's chunks are
  compressed as one continuous stream, so small chunks don't lose compression
  efficiency. TCP delivers in order and each request's chunks arrive in
  sequence even when requests are interleaved, so the client can decode them.

**Transport details.**
- `TCP_NODELAY` on both ends, so receipts and heartbeats aren't held back by
  Nagle's algorithm. Check ssh's behaviour for small forwarded messages in
  testing.
- TCP is full-duplex. Both ends must read and write independently (separate
  reader/writer threads or non-blocking I/O), so a blocked write never stops
  receipts or commands from being read.
- Sample timestamps are used for data and the frame grid. The server's own
  monotonic clock is used only for transport timing (§5.1): it records when it
  sent each message, so messages need carry only an id.
- A history chunk is one message, so live data and heartbeats can't
  interleave inside it. If the link suddenly collapses (e.g. Wi-Fi from
  200 Mbit/s to 2 Mbit/s), a large chunk already in flight can take many
  seconds. The client therefore counts **any received bytes as liveness**
  (§10.1), and the server's send timeout is **progress-based** (§7.5). Live data
  behind such a chunk waits until it completes; this transient is accepted, and
  the chunk ceiling is tunable.

### 7.5 Server requirements
- The heartbeat and live push do not depend on history reads, so slow disk
  reads never cause false disconnects or delay live data.
- Respect `--read-from-disk` as today. A range the server can't read returns
  no samples, never zeros, and says "not readable" (§5.3).
- **Send timeout is progress-based:** drop a consumer only when its socket has
  accepted no bytes for a timeout period, and free its resources. (The current
  consumer socket has no write timeout at all.)
- Keep per-connection state: flow control (window, delivery rates R and
  R<sub>h</sub>, RTT<sub>min</sub>, queueing delay), the overload warning, and for each subscription
  the live-push state of §7.3 (arrival cursor, finished blocks, frame-boundary
  condition). It is discarded on disconnect.
- **Dead-client detection:** the server drops a connection, and frees its
  state and any open history reads, after ~10 s with **no message of any kind**
  from the client. The client guarantees at least one message per second: a
  receipt, or else a **progress message** (§7.2). TCP keepalive may be enabled
  as well. Without this, a client that vanished on a quiet link would be kept
  for up to ~15 minutes (TCP's own retry limit).
  - Receipts alone are not enough: a client in the middle of a large chunk on a
    link that has suddenly slowed has no complete message to receipt, possibly
    for many seconds, yet is healthy.
  - "Alive while the socket still accepts bytes" is not enough either: on a
    quiet link a vanished client's socket keeps accepting small messages into
    its buffers for a long time.
- **Accept loop:** hand each accepted socket to its own thread **before**
  reading its `Registration`, and poll for new connections quickly. Today the
  accept thread sleeps 500 ms when idle and reads each registration itself with
  a 10 s timeout, so one stalled client blocks every new connection for longer
  than the client's 5 s handshake timeout. This fix also benefits existing
  clients.
- **Listen on IPv6 as well as IPv4**, so clients resolving `localhost` to
  `::1` can connect: one dual-stack `[::]` socket with `IPV6_V6ONLY = 0`
  (binding `0.0.0.0` and `[::]` separately on one port fails on Linux unless the
  IPv6 socket is v6-only).
- **Server latest time** = maximum stored sample timestamp across all streams
  (§5.2), maintained as samples are written.
- **Metadata identity includes `gain_off` and `rate`** (§7.3), so a change
  starts a new chunk with the new metadata.
- **Preceding sample:** return the latest sample ≤ *t*<sub>0</sub> for a
  range, or say "none exists" / "not readable" (§5.3). Today the preceding
  chunk is kept but `read_last_interval` filters its samples out, and
  `get_chunks` looks back only one file, so a sparse field may need a deeper
  lookback.
- **Database id file** (§10.1): create it when the store is created, or on the
  first start of an existing store that lacks one.

### 7.6 Live overload (link slower than the live data rate)
When the link can't carry the live data, the datasource **warns and does
nothing else**. There is no automatic degraded mode.
  - **History gate:** the server sends no history chunk while the queueing
    delay *q* (§7.4) is above `LIVE_LIMIT` (default 1 s). The gate has no state:
    history resumes as soon as *q* is back at or below `LIVE_LIMIT`, and the
    window (§7.4) then adjusts by itself. Flow control keeps history's share of
    *q* near `Q_ALLOW`, so *q* above `LIVE_LIMIT` means the throttle failed or
    live data alone doesn't fit; either way, history can only make it worse.
  - **Warning:** the server reports the link as **overloaded** once *q* has
    stayed above `LIVE_LIMIT` for `LIVE_LIMIT_HOLD` (default 3 s), and clears
    it once *q* has stayed at or below `LIVE_LIMIT` for `LIVE_LIMIT_HOLD`. The
    flag travels in the link statistics (§7.2). `STATUS` shows it with the
    queueing delay, and the client logs each change.
  - **What happens while overloaded:** nothing out of the ordinary. Writes
    block on the full socket and TCP holds the queue, so server memory doesn't
    grow. Live data falls behind; once it falls behind the live tail, the server
    reads it from storage (§7.2). Live data arrives late but complete, and
    catches up when the link allows. A socket that accepts no bytes at all for
    `SEND_STALL_TIMEOUT` is still dropped (§10).
  - **Remedy:** the user's. Thin the vectors with "read 1 sample per N frames"
    in the data range dialog, use fewer fields, or lower the frame rate. A key
    or button to toggle thinning is a possible future Kst feature; it isn't
    part of the datasource.

  An automatic degraded live mode (thinning at one sample per frame, with
  recovery hysteresis) was built and measured, then removed on 2026-11-28 (user
  decision). Leaving it can't be judged from *q*, because thinned data says
  nothing about whether full-rate data fits. On a 300 ms path with 0.1% loss,
  each TCP retransmission raises *q* by about one RTT, and with `RECOVER_TIME`
  doubled the recovery test was practically never met: sessions stayed thinned
  for good after the link improved. A robust manual remedy is better than a
  flaky automatic one, and the user's remedy is needed anyway for links too slow
  even for thinned data.

## 8. Client cache

- One cache per source, holding samples for each scalar field **and each
  virtual field** (§5.4) as a **set of time intervals**, keyed by (field,
  decimation mode), where a virtual field's decimation mode includes *N*,
  point/mean and phase. Intervals merge as they grow together and are released when
  no vector covers them. A virtual field's entry holds one tagged value per
  block, so decimated count-from-end vectors cost little against the budget.
  (Matrices are held per `DataMatrix`, §5.5, not here.)
- **Live window, the same span H for every subscribed field**: raw samples from
  *latest − H* to *latest*, where

  H = max(lateness tolerance, min(longest live span,
  budget ÷ current cache byte rate))

  The **cache byte rate** counts live-pushed data only. History and back-fill
  are not counted, so a history load does not shrink H and evict what it just
  loaded. It is bytes per second of **data time** (the advance of the newest
  live-pushed sample), not wall time, and carries over reconnects: a backlog
  that lands in a burst after a stall (suspend, SIGSTOP) covers as much data
  time as it took to produce, so it does not shrink H either. (Added 2026-11-30
  after the bee smoke soak: by wall time a 30 s stall cut H from 3600 s to 375 s.)

  - The **longest live span** is the longest span among the source's
    count-from-end and read-to-end vectors (a read-to-end vector's span is from
    its start to the end, so the budget usually limits it).
  - The **lateness tolerance** (tunable, default 60 s) is a **hard floor** on H,
    even with no count-from-end or read-to-end vectors and even when the budget
    binds, so data up to that late is always back-filled for subscribed fields.
    Cache memory therefore stays within max(budget, lateness tolerance × cache
    byte rate); for the 276-field session the second term is about 13 MB.

- **Budget**: in MB, configurable per source. Default 256 MB. It
  rarely binds: the 276-field heavy session caches at roughly 210 kB/s after
  thinning, so 256 MB holds about 20 minutes. When it binds, H shrinks for all
  fields together.
- **Data older than the live window**, and everything for fields that aren't
  subscribed (§6), is fetched (raw or as a virtual field), resampled, handed to
  Kst and dropped. Kst's vector is then the
  only copy, and re-reads fetch again.
- A **staging area** holds pushed live data and delivered history until Kst
  consumes it.
- Fixed-range reads that touch the live edge use the live window for the part
  they overlap, and nothing more.

## 9. Kst core changes

1. **Dirty frame ranges** (new, optional), designed for **several consumers**
   of the same field (e.g. a raw and a decimated vector, or two plots):
   - Each dirty range carries an increasing **update serial**, and ranges are
     keyed by (field, decimation mode), so raw and virtual-field entries are
     separate (§8).
   - Each `DataVector` keeps the last serial it has seen and asks for "ranges
     since serial *s*" (e.g. `DataSource::dirtyFrameRanges(field, mode, s)`),
     re-reading only those.
   - Each `DataVector` **registers** with its source as a dirty-range consumer
     when created and **unregisters** when destroyed or purged (alongside the
     subscribe and unsubscribe of §6). A new consumer starts at the current
     serial. Whenever a vector's key changes (its start frame, and with it the
     phase, or its *N* or point/mean mode is edited), it unregisters,
     re-registers under the new key and does a full re-read.
   - The source prunes ranges once every registered consumer has passed them.
     Reading never clears ranges for other consumers, and a consumer that has
     gone away can't hold ranges forever.
   - Existing datasources keep `framesToRecheck()`.
2. **Decimated read** (new, optional): one call for a frame range with skip and
   an averaging flag. `DataVector` uses it when the datasource supports it and
   falls back to the current per-sample loop otherwise.
3. **Vector creation**: SSDB vectors take their full length immediately, start as
   NaN, and fill in newest-first through dirty ranges.
4. **Progress hook**: virtual `loadProgress()` (pending / done; the default
   reports nothing pending) on `DataSource`. For change notification, reuse the
   existing `DataSource::progress(int, QString)` signal if its semantics fit;
   add a new signal only if they don't. No UI in this project.
5. **Matrix dirty notification**, equivalent to (1) for matrix frames.
6. **Session loading** when the server cannot be reached: the source is created
   in the disconnected state and keeps retrying. Unlike file sources, there is
   no "change file" dialog. The data wizard still fails fast: its 5 s budget
   covers DNS, connect, handshake and field list, so it uses whatever budget
   remains for the handshake, skips the old-server fallback (§7.1), and reports
   "timeout" if the budget runs out.
7. Plugin ABI / interface IID changes as needed, with Kst and plugins rebuilt
   together.
8. **Update modes** for SSDB sources, using Kst's existing `UpdateCheckType`:
   - **File mode (default for SSDB):** the network thread requests an update
     whenever a processed packet changed something for this source: new
     samples, dirty ranges (including back-fill and history chunks), a frame
     advance, or a change in `STATUS` or `CONNECTED`. The link scalars change
     with nearly every packet, so they **don't** trigger; their new values are
     picked up at the next update. Heartbeats with nothing new, and the
     client's own receipts, don't trigger.
     The request reaches the GUI thread as a **queued Qt signal**, and the
     plugin calls `UpdateManager::doUpdates()`.
   - **Coalescing:** if an update request is already queued to the GUI thread,
     no further one is queued. `UpdateManager`'s minimum period limits the rest,
     and it already skips updates while a previous one is in progress.
   - **Timer mode:** as for other datasources, polling at the update period. It
     reads only local memory, so polling is cheap.
   - Other datasources keep their current default (timer mode); "file mode" for
     SSDB is internal and can't fail the way file watching can.
   - **Kst core change needed:** today `DataSource::startUpdating(File)` is not
     virtual and installs a `QFileSystemWatcher` on the source's filename (here
     an `ssdb://` URL), and the base constructor already calls
     `startUpdating(Timer)`. SSDB must be able to select its update type
     without a file watcher and stop the timer chain in file mode, e.g. by
     making `startUpdating` virtual.
9. **Fix Kst's count-from-end skip alignment** (an existing bug that affects
   every datasource). In `datavector.cpp`, `new_f0` and `new_nf` are now
   `double`, but the alignment code was written for integer division:
   `new_f0 = ((new_f0 - 1) / Skip + 1) * Skip` no longer rounds and
   `new_nf = (new_nf / Skip) * Skip` is an identity. Count-from-end skip vectors
   therefore reach past the end of data and relabel their samples one frame
   later on each update.
   - Fix the rounding (e.g. `std::floor`).
   - **Align so the last block is always complete:** end the vector at the last
     complete block boundary (a multiple of *N*) and start *N* × (number of
     outputs) frames earlier. Count-from-end phase is then always 0, the last
     block is never partial, and a decimated live-edge plot lags by at most one
     block.
   - Regression test with a dirfile, since the bug isn't SSDB-specific: a
     sliding count-from-end skip vector keeps its samples on multiples of *N*,
     never relabels them, and never reads beyond the frame count.

## 10. Reconnection and errors

### 10.1 Rules
- **Heartbeat**: the server sends one on a fixed ~1 s period (§7.2). The client
  declares the link dead after **5 s** in which **no bytes at all** have
  arrived. Any received bytes count as liveness, including the middle of a
  large history chunk on a link that has suddenly slowed (§7.4). This mainly
  catches server-side dropouts.
- **Immediate connection check or reconnect** on network reachability change
  or system resume. eg Qt `QNetworkInformation` and the logind
  `PrepareForSleep` signal (this is a suggestion only).
- **Backoff**: from 0.5 s up to **5 s**, with jitter. Retrying never stops while
  the source is open.
- **Connection attempts:** an attempt succeeds only when the protocol handshake
  completes, not when TCP connects. Through an ssh tunnel, `connect()` to the
  local port can succeed while the far side fails:
  - **Refused** (nothing listening; tunnel not up yet): failed attempt.
  - **Closed before the handshake completes** (tunnel up, database behind it
    unreachable): failed attempt.
  - **No handshake reply within the handshake timeout** (≈ the 5 s dead-link
    timeout; e.g. a tunnel whose ssh session has silently died): abort, failed
    attempt.
  - The **backoff resets only after a successful handshake**, never on TCP
    connect alone, so the client never loops at the minimum interval against a
    dead database.
  - `STATUS` distinguishes these cases (e.g. "connection refused (database not
    running, or tunnel down?)", "closed during handshake: database
    unreachable behind tunnel?", "handshake timeout", "protocol unsupported
    (old server?)", "connection closed by the database", §7.1).
- **Database identity:** the handshake reply carries a **database id**: a
  **random UUID** stored in a small file in the database's data root. The
  server writes it when the store is created, or on the first start of an
  existing store that lacks one (§7.5). The reply also carries the readable
  data-directory path, which `STATUS` shows.
  - **Same id on reconnect:** resume (below). This includes a server restart
    that lost some data: samples Kst received that the server lost remain until
    *Reload*.
  - **Different id on reconnect:** **automatic reset**, exactly as if the user
    pressed *Reload* (frame count, cache and vectors start again). `STATUS`
    reports why. This also covers a tunnel now pointing at a different database.
  - Because the id is stored with the data, a database recreated in the same
    directory gets a new id (detected), and a changed hostname or a different
    mount path for the same data keeps the old id (no unnecessary reset).
- **Resume** (same id): re-register fields by name. (Database tokens are
  deterministic, `rapidhash(name)` wrapped in a structure-specific variant, so
  they don't change across restarts, but re-registering is cheap and the
  per-connection compact tokens are new for each connection anyway.) Live push restarts from now. The gap from
  each field's last received sample to now is fetched with **ordinary history
  pulls**, under flow control. In-flight history requests are re-issued.
- **All timing constants** (server send interval, heartbeat interval, dead
  timeout, handshake timeout, backoff, receipt interval, `Q_ALLOW`, R and R<sub>h</sub> averaging
  period, window and chunk limits, `LIVE_LIMIT`, `LIVE_LIMIT_HOLD`, dead-client
  timeout) sit in one clearly marked block of `#define`/`const` values for
  tuning, together with the lateness tolerance (§8). The receipt interval
  defaults to the Kst update period (`general/minimumupdateperiod`) ÷ 2.
- ssh tunnels are outside Kst's control. The docs recommend for sysadmins:
  - **autossh**, with `ServerAliveInterval` / `ServerAliveCountMax` set, so a
    tunnel whose session has died is noticed and replaced quickly;
  - keeping the database id file with the data when moving or copying a
    database: copying it makes the copy look like the same database.

### 10.2 Expected behaviour

While disconnected, the frame count freezes, plots keep their data, and
`STATUS` / `CONNECTED` report the state. After reconnecting, the gap fills
through history pulls, showing ZOH until it arrives.

| Situation | Detected by | Behaviour |
|---|---|---|
| Client Ethernet unplugged | reachability event | Disconnected at once. Replugging triggers an immediate reconnect and gap fill. |
| Wired → wireless, VPN up or down | interface change | The old socket is dropped proactively and the client reconnects at once. The heartbeat is the backstop. |
| Laptop sleep → resume | resume event | The old socket isn't trusted. Immediate reconnect, then the gap is filled. |
| Client moves network | as above | As above. The ssh tunnel also needs autossh. |
| Blip under 5 s | — | TCP retransmits. Latency spikes briefly. No disconnect. |
| Internet path down | heartbeat (5 s) | Backoff retries. Reconnects within ≤5 s plus jitter of the path returning. |
| Server Ethernet unplugged briefly | heartbeat | As above. The server drops the stale consumer. |
| Database restart, same disk | connection closed | Retries until it's back, then re-registers by name and resumes. Lost-but-received data stays until Reload. |
| Server reboot or power cut | heartbeat | As above. |
| Server slow (disk reads) | — | Not a disconnect. History is slower; live data and heartbeat are unaffected. |
| Database empty | — | Connected, frame count 0. |
| ssh tunnel dies | refused, or heartbeat | Kst keeps retrying until the tunnel returns. |
| Tunnel up, database behind it down | connect succeeds, then closed before handshake | Failed attempt; backoff continues; `STATUS` says the database is unreachable behind the tunnel. |
| Tunnel's ssh session silently dead | handshake timeout | Failed attempt; retry until autossh replaces the tunnel. |
| Reconnect reaches a different database | database id changed | Automatic reset, as if *Reload* were pressed; `STATUS` says why. |
| New client, old server | closed during new handshake; old registration works | Retried with backoff; `STATUS` says "protocol unsupported (old server?)". |
| Link suddenly much slower, large chunk in flight | bytes still arriving | Not a disconnect (any bytes count as liveness); live data waits for the chunk to finish. |
| Session opened while server down | first connect fails | Source created disconnected; it fills in when the server appears. |
| Link slower than live data | queueing delay above `LIVE_LIMIT` (1 s) for `LIVE_LIMIT_HOLD` (3 s) | No history while *q* > `LIVE_LIMIT`; overload warning in `STATUS` (§7.6). Live data falls behind but arrives complete. The user thins the vectors, uses fewer fields or lowers the frame rate. |

## 11. Configuration and FFI

### 11.1 Configuration
- Datasource dialog settings:
  - frame rate (default 5 Hz; changing it resets the source),
  - cache budget (MB; caps the uniform live window H, §8).
- Stored per server address in settings and in the session, as before. The
  settings key is the address as typed (normalized `host:port`), not what it
  resolves to: `localhost:43234` and `127.0.0.1:43234` are separate entries.
- End delay and repair window are removed.

### 11.2 C API / memory
- Every buffer crossing the FFI boundary is released by an explicit
  `*_free` function in the same library, or is written into a caller-provided
  buffer. **Never** `free()` Rust-allocated memory from C/C++.
- Explicit status codes and lengths on every call. Errors are distinguishable from
  "no data". No `println!` error paths.
- **Errors from background threads** (connection, protocol, runtime) are
  reported through a status query and/or a callback, not the thread-local
  `telemetry_get_last_error`, which only works for the calling thread. The
  thread-local remains only for errors from synchronous calls.
- The thread-safety contract is documented for each function.
- **Address resolution happens in the library:** the plugin passes a host name
  and port, and the library resolves it and tries every address
  (`telemetry::Consumer::connect_any` already does this; the plugin today uses
  `consumer_new_numeric`, which skips DNS). Together with the server also
  listening on `[::]` (§7.5), this fixes `localhost` → `::1`.

## 12. Testing and acceptance

### 12.1 Environments
- netem profiles for the four use cases (§3), using Linux network namespaces +
  `tc netem`, run directly and through `ssh -L`.
- **Profiles** (added 2026-11-27). The numbers are notional, pessimistic but
  plausible; the point is a realistic range. Real links, Starlink especially,
  drop out in **bursts**, so bursts and outages are modelled explicitly:

  | Profile | RTT | Jitter | Rate | Steady loss | Bursts / outages |
  |---|---|---|---|---|---|
  | case 1, local | – | – | – | – | – |
  | case 2, LAN | 2–10 ms | ±2 ms | 200 Mbit/s | – | jitter stress variant |
  | case 3, `uoft-princeton` | 20 ms | ±2 ms | 100 Mbit/s | 0.1% | one 1–2 s outage per soak |
  | case 4, `nz-hotel` | 240 ms | ±50 ms, spikes to 1 s | 3 Mbit/s, bufferbloat | 2%, bursty | multi-second bursts of several %; 10–60 s drops |
  | `mcmurdo-starlink` | 150 ms | large | ~10 Mbit/s | 2%, bursty | delay step + loss burst every ~15 s; multi-second outages; high-loss mode (10%+) |
  | `slow-bursty` | 250 ms | – | 0.3 Mbit/s | 2%, bursty | – |

  - Loss is correlated (Gilbert–Elliott), not only independent. Outages
    (100% loss for N s) are scripted separately. Bufferbloat is a netem `rate`
    with a large queue `limit`. Starlink steps the delay and adds a brief loss
    burst every ~15 s.
  - Each case also has a **clean variant**: the same RTT and rate, 0.1%
    independent loss, no spikes, bursts or outages (case 4 clean: 300 ms,
    3 Mbit/s; slow clean: 300 ms, 0.3 Mbit/s).
- **How results are judged:**
  - The §12.3 targets are pass/fail on the clean variants.
  - The bursty profiles are judged on behaviour: no false disconnect for blips
    under 5 s, correct gap fill, no crash or memory growth, back within target
    a few seconds after each burst, and the overload warning only when
    warranted.
    Their latency and fill figures are reported.
  - "Link rate" in the link-fill target means the throughput of one TCP
    connection on the same profile, measured back to back with iperf3 (through
    the tunnel for `ssh -L` runs), not the configured netem rate. A lossy link
    caps one TCP connection far below the netem rate.
- Case 1 and case 4 run the full fault table. Cases 2 and 3 run a link drop and
  a database restart. Case 2 adds a jitter stress test.
- A **synthetic contributor** reproduces the heavy load deterministically:
  - 1400 fields: mostly 5 Hz, 24 at 500 Hz, 6 at 1000 Hz,
  - some irregular timestamps,
  - fields arriving late by a configurable lag,
  - a couple of matrices.

### 12.2 Correctness
- **Reference resampler**: fetch raw samples through the *existing* raw samples
  API and resample them in simple test code using the §5.3 rule. Datasource
  output must match, including NaN before first appearance, back-fill and
  decimated values as defined in §5.4. (The old plugin is not used as an
  oracle.)
  - The existing raw API selects [start, end), the opposite of the spec's
    convention, so the reference requests a **wider** raw range and applies the
    spec's intervals itself.
  - It **never uses the existing resampled API**, which fills missing data with
    zeros.
- **Chunk-boundary test**: after newest-first loading completes, the result is
  identical to a single bulk load, with no NaN at chunk boundaries.
- Unit and property tests:
  - resampling,
  - back-fill into arbitrary ranges,
  - decimation,
  - interval-cache merge and eviction,
  - frame-count rules,
  - the shared grid-time function at frame periods that aren't whole
    nanoseconds (e.g. 3 Hz): server and client agree on every boundary,
    including time-to-index conversions (frame count, thinning, block
    membership) for samples exactly on and 1 ns either side of a boundary; and at
    **epoch scale** (frames ≈ 10¹⁰, spf = 200), with no overflow.
- **Multi-consumer dirty ranges:** two vectors on the same field (raw and
  decimated, and two raw) both see every back-filled range, whichever updates
  first.
- **Codec round-trip fuzzing**: encode, decode, and require bit-identical output
  for irregular and duplicate timestamps, huge gaps, NaN and infinity, empty and
  single-sample blocks, and every native type.
- **Thinning test:** for bursty fields (far faster than the `rate` hint),
  resampled output from thinned data is identical to output from the full data.
  (Each field arrives in time order, §5.3; fields that lag the others are
  covered by the routine-lateness test, §12.4.)
- **Boundary test:** samples placed exactly on grid points, decimation-block
  boundaries and history-chunk boundaries land in the interval that ends there
  (§5.3), with no duplicates or gaps.
- **Virtual-field tests:** decimated point and mean vectors match the reference
  computed from the raw samples (output *i* = plain mean over
  [b<sub>i</sub>, b<sub>i+1</sub>), NaN ignored, empty blocks held). After late
  samples arrive, a live decimated vector matches the reference computed from
  the final data. Two fixed-range skip vectors with the same *N* but different
  phase each get correct blocks.
  - **Alignment check:** on evenly sampled synthetic data, an SSDB boxcar vector
    matches Kst's own boxcar of the same data (e.g. via a dirfile written from
    it, or the `dirwriter` output), with no block offset. Run it at frame rates
    whose periods are whole nanoseconds (e.g. 5 Hz), with the dirfile starting
    on a multiple of *N* epoch frames so the phases match.
  - **Wire-volume check:** a live decimated count-from-end vector sends about
    one value per field per block, no partial blocks and no revisions. After a
    dropout, the last block before the gap is sent when the field resumes.
- **Subscription tests:** fields used only by fixed ranges that don't include
  the latest data receive no live push; a count-from-end load on a slow link
  doesn't fetch data that has already scrolled out of the window.
- **Metadata-change test:** a field re-registered mid-range with **only** a new
  gain/offset (and separately, only a new `rate` hint) starts a new chunk on the
  server and converts correctly on both sides of the change.
- Memory safety: ASan or valgrind on C++, Miri on the Rust FFI layer.
- Compatibility: dirwriter, flight tools and the existing `telemetry` tests pass
  unchanged against the modified server.

### 12.3 Performance targets

| Metric | Target |
|---|---|
| Live latency (frame available, i.e. server latest time crosses the frame's boundary → frame shown in Kst), no history load | ≤ one-way delay + update period + 50 ms (p95) |
| Live latency during a heavy history load | **< 1.2 s** (p95) on every case where the link carries the live data. (Raised on 2026-11-27 from a 500 ms target on cases 1–3 to 1 s: measured 0.3–0.82 s, already far better than datasources that show no updates during a load. Raised to 1.2 s on 2026-11-28 with `Q_ALLOW` at 500 ms: case 4 measured 1.08–1.17 s. Throughput comes first; latency fixes only if they don't cost it. `Q_ALLOW` against this target is noted for future tuning, §14.) |
| Subscription change → live data flowing | ≤ RTT + update period + 50 ms |
| Link fill during a history load | history + live ≥ **95%** of the link rate when the link is the limit; otherwise history ≥ 80% of the server read rate (measured on localhost; fast-link shortfall accepted for now, §14) |
| Opening a 276-field session | live data within a few RTTs; history limited by throughput |
| Wire bytes per sample | recorded per field type |
| GUI thread | no I/O. The SSDB part of an update takes < 10 ms |
| Memory | the cache stays within max(budget, lateness tolerance × cache byte rate) (§8) |

Latency targets are measured in file mode. They exclude the intrinsic lag of
up to one frame period between a sample's time and its frame becoming
available (§5.2).

**Update-mode test:** record frames per update and the delay from frame
completion to display:
- file mode at a 30 Hz Kst update rate with 5 Hz frames: at most one new frame
  per update, delay ≤ one update period, no 0/2 pattern;
- update rate equal to the frame rate (both modes): the beat is present but
  bounded (0, 1 or 2 frames), matching other datasources;
- a session whose own fields are quiet while other streams advance: frame
  advances still arrive within one send interval (no 1 s jumps);
- back-fill and history chunks trigger updates in file mode, and triggers are
  coalesced (no growth of the GUI event queue at ~100 packets/s).

### 12.4 Fault and endurance tests
- Each row of §10.2 is scripted:
  - `ip link down`,
  - moving the client to another interface,
  - `kill -9` and restart of the database,
  - `iptables DROP` for 3 s and for 30 s,
  - `SIGSTOP`/`SIGCONT` to simulate sleep,
  - killing ssh,
  - tunnel up with the database stopped (connect succeeds, then closes),
  - tunnel whose ssh session is silently dead (e.g. `iptables DROP` on the ssh
    connection only): handshake timeout,
  - reconnecting to a different database on the same port: automatic reset,
  - a new client against an old (unmodified) server: `STATUS` reports
    "protocol unsupported",
  - a sudden bandwidth drop (e.g. netem 200 → 2 Mbit/s) while a large chunk is
    in flight: no false disconnect,
  - a stalled client during the handshake: other clients still connect
    promptly (accept loop).

  Each test checks reconnect time, correct gap fill, no crash and no memory
  growth. For the tunnel cases, it also checks that the backoff doesn't reset on
  TCP connect alone and that `STATUS` reports the right cause.
- A **24 h soak test** with periodic faults: memory stays flat, and the cache
  doesn't drift from the database.
- Several Kst sessions on one client, and several databases on one server.
- **Routine lateness:** about a third of the synthetic providers run
  consistently 0.5–2 s late. Check that back-fill is correct and that the SSDB
  part of each Kst update stays under 10 ms with many small dirty ranges per
  update.
- **Flow control:** during heavy history loads, live latency and link fill
  meet §12.3 on all four profiles, with and without ssh, including at a 30 Hz
  Kst update rate. A client stalled with `SIGSTOP` stops history at the server
  within one window. A disk-limited server doesn't inflate the window. On the
  LAN and NZ profiles the window reaches a full link within a few seconds of a
  load starting.
- **Live share:** a history load on the NZ profile with live data using
  about half the link: link fill ≥ 95% and live latency within the §12.3
  figures (the window sized from the history rate keeps queueing at about
  `Q_ALLOW`, whatever the live share).
- **Slow link:** a history load at ~0.3 Mbit/s keeps the link ≥ 95% full (4 kB
  chunk floor).
- **Dead-client detection:** a client stalled mid-chunk on a link throttled to
  2 Mbit/s sends progress messages and is **not** dropped; a client whose
  network is cut on a quiet link is dropped by the server within ~10 s.
- **Changes during a long history load** (netem steps):
  - delay step **up** (e.g. 300 → 400 ms): link stays ≥ 95% full, latency
    within target, no false overload warning;
  - delay step **down**: RTT<sub>min</sub> follows immediately;
  - bandwidth step **down** or **up**: the window follows R and live latency
    returns to target within a few seconds;
  - a load **longer than 30 min** at a stable setting: latency and fill stay
    within target throughout.
- **Overload:** on a link slower than the live data rate, the warning
  appears within a few seconds and clears once the link carries the live data
  again; no history goes out while *q* > `LIVE_LIMIT`; no disconnect and no
  server memory growth; live data falls behind, then catches up, and the final
  data is exact.

### 12.5 Manual and interactive tests
- **Manual remote test** (run by the user on a separate server):
  - scripts for the server side (database + synthetic contributor),
  - a Kst session file and a checklist for the client side; the session
    includes a label showing the link scalars (§5.7) so the link's behaviour is
    visible in Kst during the run,
  - logs to capture.
  - **Optional**: a client in Antarctica over Starlink, which exercises
    handover dropouts and variable delay.
- **Interactive test**: a checklist covering the wizard, config dialog,
  newest-first fill, back-fill, Reload, *Purge*, the `STATUS` label, sleep and
  resume, and responsiveness during large loads. Steps are split between the
  user (visual and interactive checks) and the agent (scripts, instrumentation,
  log analysis).

### 12.6 Where tests run
- Short scripted tests run locally. netem and namespace tests need root.
- The university server (i7-4790K, 32 GB, Ubuntu 24.04) is used for:
  - the database host of the soak test and nightly runs,
  - a real case-3 endpoint (database there, Kst at home),
  - the database host for the manual remote test.
- The 24 h soak's clients run on a **dedicated computer** over the internet,
  not on the development laptop (2026-11-28).

  Upgrading it to 26.04 is recommended if Kst itself runs there, so its Qt
  version matches the dev machine.

## 13. Deliverables

This spec describes the complete target design. This project delivers all of
it:
- new protocol handler in the server, including flow control (§7.4), the
  history gate and overload warning (§7.6), per-subscription live-push state and dead-client detection
  (§7.5),
- **server changes that also benefit existing clients** (§7.5):
  - metadata identity including `gain_off` and `rate`,
  - accept loop that doesn't serialise handshakes,
  - one dual-stack `[::]` listening socket,
  - progress-based send timeout,
- other server additions (§7.5): server latest time from sample timestamps,
  returning the preceding sample (or "none exists" / "not readable"), the
  database id file,
- client library (threads, cache, receipts, reconnection),
- new `telemetry_c` API with explicit frees and background-thread error
  reporting (§11.2),
- Kst core APIs (§9), including SSDB update-type handling without a file
  watcher and consumer registration for dirty ranges,
- the Kst count-from-end skip alignment fix (§9 item 9), which affects every
  datasource,
- plugin rewrite, including `STATUS`, `CONNECTED` and the link scalars (§5.7),
- the test harness (netem profiles, synthetic contributor) and all tests in
  §12.

**Later projects** (out of scope, §4): progress UI, vector streams, selectable
origin, shared client daemon, staleness metadata, migrating existing apps.

## 14. Remaining open items

All design decisions are made. What remains are values to settle by
measurement, and checks to do before building on assumptions.

**Tunable defaults to confirm** (from the netem tests, §12; all live in the
tunable-constants block, §10.1). All have initial values; change them only if
testing shows better ones:
- `Q_ALLOW` (500 ms), the averaging period for R and R<sub>h</sub> (0.5 s),
  and the chunk floor (4 kB; changed from 8 kB on 2026-11-27, confirm with
  netem) (§7.4),
- `LIVE_LIMIT` (1 s) and `LIVE_LIMIT_HOLD`, how long *q* must stay above or
  below it to set or clear the overload warning (3 s) (§7.6),
- the dead-client timeout (~10 s) (§7.5),
- the lateness tolerance (60 s) (§8),
- the server's live-tail retention (5 s) and the 64 kB start window (§7.4;
  changed from 256 kB on 2026-11-27 after the slow-link netem runs).

All of these live in `ss/cmd-tlm/telemetry/src/subscriber/tunables.rs`. For tuning runs each
can be overridden without rebuilding by an `SSDB_TUNE_<NAME>` environment
variable (durations as `<NAME>_MS`), read once per process by server and
client; overrides are logged and a mistyped name is a startup error.

**Noted for future work** (user decisions, 2026-11-28; not part of this
project):
- **`Q_ALLOW` against load latency.** 500 ms loads about 4% faster than 300 ms
  on a 3 Mbit/s link (case 4: 63.8 against 67.6 s) and costs about 0.4 s of
  live latency during a load (p95 1.08–1.17 s against 0.65–0.71 s). The
  §12.3 target was raised to 1.2 s to keep 500 ms for now; revisit both
  together.
- **Fast-link throughput.** On a LAN a 1 h heavy load runs at about 40–55% of
  the server's single-thread read rate (target 80%, §12.3), accepted for now:
  it takes 4–5 s. The server's history preparation limits the first half of a
  load and the client's cache inserts the second, so the remedy is parallel
  history preparation on the server plus cheaper inserts, for at most about
  1.5×.
- **Lossy fast paths (case 3).** TCP's congestion control (cubic under random
  loss) sets the rate, not our window: `Q_ALLOW` at 2 s made no difference.
  BBR on the server socket is the only lever found. It needs a system change
  (loading `tcp_bbr`) and was not tried.
- **Thinning toggle in Kst.** A key or button for "read 1 sample per N frames"
  as the user's remedy for an overloaded link (§7.6).

**Preliminary checks** (§13):
- that the server can cheaply return the latest sample at or before the start
  of a range, and the lookback depth needed for sparse fields (§5.3, §7.5),
- baseline server read rate on localhost (needed for the §12.3 throughput
  target).

**Code facts confirmed by review** (checked against the code in the reviews):
metadata identity in `timed.rs` ignoring `gain_off` and `rate` (§7.3),
arrival-order storage (§5.3), `LatestTime` returning arrival time (§5.2), the
accept loop's 500 ms sleep and 10 s registration timeout (§7.5), postcard
encoding (§7.1), the missing write timeout (§7.5), the raw API's [start, end)
convention (§12.2), the server binding only `0.0.0.0` (§7.5), and Kst's broken
count-from-end skip alignment (§9 item 9).

## 15. Reference files

- Reference (do not edit): `kst-plot/src/datasources/ssdb_old/` (`ssdbsource.cpp`,
  `ssdbsource.h`, `README.md`).
- To rewrite: `kst-plot/src/datasources/ssdb/`.
- Kst core: `src/libkst/datasource.{h,cpp}`, `datavector.{h,cpp}`,
  `updatemanager.{h,cpp}`.
- Client C API: `ss/cmd-tlm/telemetry_c/` (`src/consumer.rs`, `c/flightapi.h`).
- Protocol and server: `ss/cmd-tlm/telemetry/src/` (`interface.rs`,
  `consumer.rs` — note `StreamedConsumer`, `database.rs` — streaming loop and
  `CONSUMER_DELAY`).
- Inspiration for push mode: `ss/cmd-tlm/dirwriter/`.
