# SSDB datasource rewrite for high-latency links — implementation plan

## Context

The spec (`src/datasources/ssdb/ssdb_rewrite_for_latent_links.md`) replaces the
SSDB datasource, which runs every operation as a synchronous request/response
on the Kst GUI thread and is unusable at ~300 ms RTT. The replacement has these parts:
- a new push/pull protocol on the existing server port (live data pushed, history pulled under a
  server-owned flow-control window);
- a Rust client library that owns the connection, cache, receipts and reconnection;
- a new `telemetry_c` API;
- optional Kst core APIs (dirty ranges, decimated reads, update type);
- a thin plugin.

No `ssdb_rewrite_checks.md`, `_plan.md` or `_progress.md` exists yet, so this is the start of the
project.

**On approval, the first action is to save this plan as
`src/datasources/ssdb/ssdb_rewrite_plan.md`** (the location the spec asks for). Then create
`ssdb_rewrite_progress.md` there, with a status line for each phase below.

Repos: `kst-plot` and `ss/cmd-tlm`. All work goes on the existing, already
checked-out `ssdb-server-claude` branch in both repos; do not create other branches.
Commits only on request.

### Code facts from exploration that shape the plan
- **Server publish path:** contributor writes are published to readers through `ArcSwap` snapshots
  at most every 200 ms (`min_publish_period`), and each publish clones the live chunk
  (`telemetry/src/diskstore.rs:1043`).
  - Live push therefore **cannot** read from snapshots: it would miss goal 1 (§2).
  - Plan: a per-field **live tail** with a write sequence number, fed at write time.
- **No per-field write sequence number** exists; one must be added (§7.3 arrival cursor).
- **Preceding sample:** no API for "latest sample ≤ t0". `get_chunks` looks back one file
  (`diskstore.rs:1459`), and disk file names carry the wall-clock open time.
  - Plan: walk back through the field's file list up to a lookback-depth constant, then answer
    "not readable".
- **Timestamps:** `TimeStamp` serialises as an RFC3339 string under postcard, ~30 B each.
  The new protocol uses its own binary codec, never `TimeStamp` serde.
- **Framing:** `util` framing caps frames at 30 MB (`util/src/lib.rs:42`). That is above the 4 MB
  chunk ceiling, so no problem.
- **Kst tests:** none are built (top-level `CMakeLists.txt:82-87`), and `testDirfile` doesn't
  compile. The §9.9 regression test needs a revived test build.
- **Kst core hooks:**
  - `DataSource::startUpdating` is non-virtual and File mode installs a `QFileSystemWatcher`
    (`src/libkst/datasource.cpp:243-259`).
  - The skip alignment bug is at `src/libkst/datavector.cpp:459-466`.
  - `framesToRecheck` is consumed at `datavector.cpp:484-498`.
  - There is no consumer register/unregister hook; `setDataSource`, `change`, `changeFrames` and
    the destructors are the natural places for one.
- **Blocking on the GUI thread today:** the constructor's `init()`, `reset()` on Reload, and the
  blocking `QHostInfo` call. All are removed.
- **Incidental server bugs found** (record in the checks file; fix only if cheap):
  - `--min-chunk-age` is parsed but never applied;
  - the broken doctest at `database.rs:26`;
  - a `trace!` `unwrap()` panic at `database.rs:1150`;
  - `StreamedConsumer`'s unbounded channel.

## Architecture decisions (within the spec's "left to implementation")
- **Code layout:**
  - All new Rust code goes in `telemetry/src/subscriber/`, with modules `grid`, `codec`, `thin`,
    `decimate`, `proto`, `server/*` and `client/*`.
  - The C API goes in `telemetry_c/src/subscriber.rs`.
  - The plugin stays C++ and has no resampling logic. Resampling, the cache and dirty ranges all
    live in Rust, so the grid function really is shared by one implementation.
- **Threading:** std threads, as the existing server uses.
  - Server: per connection, one reader thread and one writer/scheduler thread.
  - Client: one reader thread and one writer thread, plus a control thread for timers,
    reconnects and subscriptions.
  - No tokio.
- **Protocol messages:** postcard-serialised enums inside the existing `util` length-prefix framing.
  Sample payloads are opaque codec blobs.
- **Compression:** decided in Phase 1 by benchmark: zstd level 1, streaming (flush per
  message), window 2^20. zstd-sys bundles its C source, so the kst-ssdb deb
  (`cmd-tlm/packaging/kst-ssdb`) needs only a C compiler.
- **Decisions approved by the user (2026-11-27):** chunk floor 4 kB; the overload drain ends
  when queued history is receipted and the degrade decision uses a round trip sent after the
  drain; all fields of one history request share one decimation; `localhost` is no longer mapped
  to 127.0.0.1 (settings keys are the address as typed). The spec is updated to match.
- **Tunables:** one `tunables.rs` module (and a mirrored `#define` block in the plugin, for the
  client-side values it owns), as §10.1 requires.

## Phases

Each phase ends green: `cargo test --workspace`, the existing `telemetry` tests, dirwriter, and a
Kst build. Phases 1–5 are cmd-tlm; 6–7 are Kst; 8 is the test harness. The harness pieces each
phase needs (the synthetic contributor) are pulled forward.

### Phase 0 — Preliminary checks (§14) → `ssdb_rewrite_checks.md`
1. Measure the cost of the preceding-sample lookup, RAM and disk, with a throwaway bench over
   `TimeSeriesReader::get_chunks` and `ChunkReader`. Decide the lookback depth (number of files)
   for sparse fields.
2. Measure the baseline server read rate on localhost: raw reads of 300 fields over 1 h, with
   `--read-from-disk`.
3. Confirm that postcard appends `Registration` variants as a varint (unit test). Confirm that an
   old server drops the socket on an unknown variant.
4. Record the code facts above, including the 200 ms publish latency and the live-tail decision.

**Stop and ask** if a check contradicts the spec.

### Phase 1 — Shared foundations (`telemetry/src/subscriber/`)
- **`grid.rs`** (§5.1, §5.2):
  - `grid_time_ns(f, k, spf, mhz)` in u128;
  - its inverse `index_at_or_before(t, spf, mhz)`;
  - `frame_count(latest, mhz)`;
  - `first_grid_at_or_after`;
  - block membership.
  - Property tests at 3 Hz and 5 Hz, at epoch scale (f ≈ 10¹⁰, spf = 200), and for samples on a
    boundary and ±1 ns from it.
- **`codec.rs`** (§7.3):
  - native-type runs of (metadata, values);
  - delta-of-delta zigzag varint timestamps;
  - byte shuffle;
  - streaming compressor wrapper.
  - Round-trip fuzz tests: duplicate and irregular timestamps, huge gaps, NaN/inf, empty and
    single-sample blocks, every type.
  - Benchmark to choose the compressor.
- **`thin.rs`:** the grid-visible thinning rule, "last stored wins" for ties, and degraded mode as
  spf = 1.
- **`decimate.rs`:** point and mean virtual fields, (b_i − 1 ns, b_{i+1} − 1 ns] blocks, NaN
  ignored, empty blocks omitted.
- **`proto.rs`:** all §7.2 messages.
  - Client → server: Hello (mHz, update period), UpdatePeriodChanged, FieldList+Subscribe batch,
    Subscribe/Unsubscribe (mode, phase, spf), History, Trim, Receipt (ids + hold times), Progress,
    Cancel.
  - Server → client: HelloReply (db id, data path, version), LiveBatch (degraded flag and range),
    Heartbeat (q, R, RTT_min), HistoryChunk (seq, final, preceding sample or
    NoneExists/NotReadable), Error.
  - Add `Registration::Subscriber { version, name }` **at the end** of the enum
    (`telemetry/src/interface.rs:199`).
- **Reference resampler** (test-only) on the §5.3 ZOH rule, used by every later correctness test.

### Phase 2 — Server storage and accept changes (also benefit existing clients, §7.5)
- **Metadata identity:** `MetaData` `Hash`/`PartialEq` include `gain_off` and `rate` as bit
  patterns (`telemetry/src/timed.rs:195-214`). Test that changing only gain/offset or only rate
  starts a new chunk and decodes correctly on both sides of the change.
- **Accept loop** (`telemetry/src/database.rs:579-660`):
  - blocking accept on its own thread (or a 10 ms poll);
  - hand each socket to a thread *before* `recv Registration`.
  - Test: a stalled registrant doesn't block others.
- **Dual-stack listener:** one `[::]` socket via `socket2` with `IPV6_V6ONLY = 0`.
- **Progress-based send timeout** for consumer sockets: drop a consumer after N seconds with no
  bytes accepted.
- **Server latest time** (§5.2):
  - an atomic max of sample timestamps, maintained in the writer;
  - recomputed at startup from each field's last chunk (the last `.idx` entry plus a scan of that
    chunk).
- **Live tail:** a per-field write sequence number and a bounded ring of recent samples, fed at
  `write_samples`. Subscribers hold a `(seq)` cursor and are woken by a condvar or epoch counter.
  This is independent of the publish period.
- **Restart bug fix** (found in Phase 0): the last disk chunk seeded into RAM at
  startup is read without its samples (`diskstore.rs:826`). Read it in full.
- **Bulk chunk decoder** (Phase 0: ~65× faster than the per-sample reader): one
  read per chunk, slice decode to `i64` timestamps and native values. Used for
  new history and preceding-sample reads; existing readers stay unchanged.
- **Preceding-sample API:**
  - `latest_at_or_before(field, t0) -> Sample | NoneExists | NotReadable`;
  - binary search over files by first `.idx` entry, then over the `.idx`, then
    a scan of one chunk (Phase 0). No lookback-depth limit is needed;
  - NoneExists ⇔ t0 < the field's cached first-sample time;
  - NotReadable ⇔ no `--read-from-disk` and every RAM chunk starts after t0.
  - Also a time-ordered range read over (t0, t1] built on the existing chunk readers.
- **Database id:** a UUID file in the data root, created on store creation or on the first start
  that lacks it.
- **Verify:** existing tests pass, and dirwriter runs against the modified server unchanged.

### Phase 3 — Server subscriber protocol handler (`subscriber/server/`)
- **Connection lifecycle:**
  - handshake and reply;
  - an immediate heartbeat, then one every ~1 s;
  - the dead-client timeout (10 s with no message);
  - per-connection state freed on drop.
- **Subscriptions:**
  - batched FieldList+Subscribe;
  - compact per-connection tokens;
  - the reply carries metadata and the latest value (raw: latest sample; point: latest sample;
    mean: latest complete block).
- **Live push** (§7.2, §7.3, §5.4, §5.5):
  - send interval = min(20 ms, update period ÷ 2);
  - arrival cursors, thinning, and the frame-boundary-crossed condition;
  - decimated blocks sent on the field's own next sample;
  - matrices at most once per update period;
  - live data always goes ahead of history in the writer.
- **History scheduler:**
  - round-robin over requests, newest-first chunks;
  - each chunk carries its preceding sample;
  - streaming compression per request;
  - cancel and trim;
  - raw (thinned) or virtual-field mode.
- **Flow control** (§7.4):
  - per-message send times;
  - receipts → RTT_min (tiny messages only), q, R, R_h (0.5 s averaging);
  - W = clamp(R_h·(RTT_min + Q_ALLOW), 8 kB, 16 MB), starting at 256 kB;
  - chunk size = clamp(R_h·100 ms, 8 kB, 4 MB) within the space left in W;
  - history starts only after the first heartbeat round trip.
- **Degraded mode** (§7.6) — *removed on 2026-11-28 (user decision): replaced by a history gate
  and an overload warning; see spec §7.6:*
  - trigger, pause-and-drain test, enter or resume;
  - recovery with doubling `RECOVER_TIME`;
  - degraded batches marked with their frame range;
  - reduced matrix rate.
- **Tunables block.**
- **Tests:** an in-process server with the synthetic contributor (pulled forward from Phase 8), a
  minimal test client, and the reference resampler. Cover the thinning, boundary, virtual-field,
  wire-volume and subscription-scope tests from §12.2.

### Phase 4 — Client library (`subscriber/client/`)
- **Connection manager:**
  - DNS plus try-all-addresses (reuse `Consumer::connect_any`'s pattern);
  - handshake timeout;
  - failure classification: refused / closed during handshake / timeout / old server, the last via
    a fallback probe with `Consumer` + `LatestTime`;
  - backoff 0.5–5 s with jitter, reset only after a handshake;
  - 5 s any-bytes liveness;
  - Progress messages so the client sends something every second;
  - receipts batched every update period ÷ 2, with history chunks receipted immediately;
  - a `network_changed()` / `resumed()` entry point for a forced reconnect.
- **Cache** (§8):
  - interval sets keyed by (field, mode), with merge and eviction;
  - a uniform live window H = max(tolerance, min(longest live span, budget ÷ byte rate));
  - a staging area;
  - the ZOH read into caller buffers (NaN where nothing is known);
  - back-fill → dirty frame ranges with a serial;
  - consumer registration with per-consumer serials and pruning;
  - the live-push monotonic guard counter and the too-late-drop counter.
- **Subscription manager:**
  - consumers register a key (field, mode/N/phase, range kind: count-from-end / read-to-end /
    fixed, f0, nf);
  - it derives the subscription set (§6), history requests, trims and cancels;
  - history-only fetch for non-live consumers (resample → hand over → drop).
- **Matrices:**
  - one held matrix per consumer, with pending-until-frame-exposed;
  - a fixed frame is fetched on demand.
- **Resume:**
  - same db id: re-subscribe, fill gaps from each field's last sample via history, re-issue
    in-flight requests, refill degraded ranges;
  - different db id: full reset with a reason.
- **Status:** STATUS string, CONNECTED, QUEUE_DELAY / LINK_RATE / RTT (from heartbeats), and
  THROUGHPUT (local), plus a load-progress query.
- **Change notification:** an update-needed callback fires only on §9.8 triggers (not on link
  scalars, idle heartbeats or receipts).
- **Tests:**
  - the reference-resampler match;
  - the chunk-boundary bulk-equivalence test;
  - multi-consumer dirty ranges;
  - interval cache properties;
  - frame-count rules;
  - reconnect with gap fill;
  - db-id change → reset.

### Phase 5 — `telemetry_c` API (`telemetry_c/src/subscriber.rs`, generated `c/flightapi.h`)
- **Handles and lifetime:**
  - an opaque `ssdb_client*` with `ssdb_client_new(host, port, name, mhz, update_ms, budget_mb)`,
    returning immediately and never blocking on the network;
  - `ssdb_client_free`.
- **Wizard probe:** `ssdb_probe(host, port, budget_ms, out*)` for the wizard's fail-fast path
  (skips the old-server fallback).
- **Calls:**
  - field list into a library-owned list, freed with `ssdb_field_list_free`;
  - consumer register/unregister/change, returning a consumer id;
  - `ssdb_read(consumer, f0, n, double* out)` into a caller buffer;
  - `ssdb_dirty_ranges(consumer, since_serial, ...)`;
  - `ssdb_read_matrix` into a library-owned buffer, freed with `ssdb_matrix_free`;
  - status and link-scalar getters;
  - frame count;
  - load progress;
  - `ssdb_set_update_period`, `ssdb_network_changed`;
  - an update callback (fn pointer + user data), documented as called from a background thread.
- **Contracts:**
  - explicit status codes on every call;
  - background errors via status query and callback;
  - the thread-local last-error is kept only for synchronous calls;
  - thread-safety documented per function;
  - no `println!`.
- **Tests:** Rust tests, plus Miri on the FFI layer where feasible.

### Phase 6 — Kst core changes (`src/libkst/`)
1. **Test build:**
   - revive the test build behind a CMake option, `KST_BUILD_TESTS`, with `tests/CMakeLists.txt`
     (ecm_add_tests);
   - fix `testDirfile`'s `change()` signature, or write a new focused dirfile test using the
     `tests/dirfile_testcase` fixtures.
2. **Skip alignment fix (§9.9):**
   - in `datavector.cpp:459-466`, use `std::floor`;
   - end at the last complete block boundary and start N × outputs frames earlier.
   - Regression test with a growing dirfile (`tests/dirfile_replay`).
3. **New optional `DataSource` virtuals** (defaults that keep existing behaviour):
   - dirty ranges: `registerConsumer(field, key) -> id`, `unregisterConsumer(id)`,
     `dirtyFrameRanges(id, sinceSerial)`;
   - `readDecimated(...)`;
   - `loadProgress()`;
   - matrix dirty notification.
   - Reuse the `progress(int, QString)` signal if its semantics fit.
   - Bump `KST_DATASOURCE_IID` (`src/libkst/dataplugin.h:139`).
4. **Update type:** make `startUpdating` virtual (or add an override hook) so SSDB can select File
   mode without a `QFileSystemWatcher` and stop the base constructor's timer chain.
5. **`DataVector`:**
   - register in `setDataSource`/`change`/`changeFrames`, re-register on a key change;
   - unregister in the destructor and on purge;
   - re-read only dirty ranges when supported;
   - use decimated reads when supported;
   - take full length immediately, as NaN, for sources that opt in.
   - Remove the `fileType().contains("(SSDB)")` special case (`datavector.cpp:426`) if it becomes
     redundant.
6. **`DataMatrix`:** consume matrix dirty notifications. Register and unregister likewise, with the
   fixed-frame vs live-edge distinction.
7. **Session load:** a source that can't connect is created disconnected, with no
   `BadDatasourceDialog` for SSDB (`datasourcepluginfactory.cpp:84-104`).

### Phase 7 — Plugin rewrite (`src/datasources/ssdb/ssdbsource.{h,cpp}`)
- **Thin adapter over the Phase 5 API:**
  - vectors, matrices, `INDEX`/`TIME` synthesised locally;
  - `FRAMES`, `FILE`;
  - new `STATUS`, `CONNECTED`, `QUEUE_DELAY`, `LINK_RATE`, `THROUGHPUT`, `RTT`.
- **Updates:** File mode by default. The update callback → a coalesced queued signal (an atomic
  "pending" flag) → `UpdateManager::doUpdates()`. Timer mode is still selectable.
- **Config dialog:**
  - frame rate as mHz (3 decimals), where a change resets the source;
  - cache budget in MB.
- **Settings migration:**
  - a `double` Hz setting is rounded to mHz;
  - `endDelayMs` and `repairWindowMs` are ignored on load.
- **Wizard:** keep the `PreparedDataSourcePluginInterface` path via `ssdb_probe`, within the 5 s
  budget.
- **Reload:** `reset()` is asynchronous, with no blocking.
- **Network and sleep events:**
  - `QNetworkInformation` reachability → `ssdb_network_changed`;
  - logind `PrepareForSleep` over Qt DBus, if it's available at build time.
- Update `README.md`, including autossh and db-id-file advice for sysadmins.
- Revive `tests/regressions/testssdb*` against a C API stub (the pattern in `testssdbmatrix.cpp`)
  for adapter logic.

### Phase 8 — Test harness and acceptance (§12)
Read the "Handoff for Phase 8" section of the progress log first: it covers environment limits
(no passwordless sudo, no sshd/autossh), commands, ssdb-synth value formulas and gaps.

**Detailed plan (approved 2026-11-27).** Profiles and judging rules are in spec §12.1.
- Network setup:
  - netns `ssdb-srv` holds the database and synth; Kst and the probe run in the root ns;
  - two veth paths (A, B) to the service address 10.77.0.2; netem on both ends;
  - all privileged steps go through one root-owned wrapper, `cmd-tlm/ssdb-test/ssdb-netem`, with a
    NOPASSWD sudoers rule;
  - `ssh -L` runs use an unprivileged sshd inside the ns.
1. Tunable overrides: `SSDB_TUNE_<NAME>` env vars, read by the server and client config defaults;
   effective values logged.
2. `ssdb-synth` additions: timestamp bursts, `--seed`, lag on ~⅓ of fields at 0.5–2 s, a
   mid-run metadata change, single-type mode, a long backfill for a multi-GB store in
   `~/ssdb-phase8-store`.
3. New `ssdb-probe` crate. It drives `Client` like a Kst session and writes JSONL metrics:
   - frame latency, the link scalars, degraded flag, pending requests, bytes and RSS;
   - `--verify` against the reference resampler;
   - modes for subscribe latency and for opening a 276-field session.
4. A bench for the in-process range read rate (the 80% denominator).
5. Orchestrator `ssdb-test/run.py` (stdlib Python): scenarios × {direct, ssh -L}; timed netem and
   fault events; iperf3 baseline per profile; writes `summary.md` and JSON.
6. The §10.2/§12.4 fault rows, scripted (old server built from `583e9cd` in a scratch worktree).
7. Plugin `SSDB_TIMING=<file>` log: SSDB time per update, frames per update, frame → exposure
   delay. Runs real `kst` offscreen with session files.
8. A §12.2 coverage audit, filling the gaps: metadata change, wire volume, subscription tests,
   boxcar vs dirfile, valgrind/ASan, compatibility.
9. Multi-session and multi-database runs.
**Order for the rest of Phase 8** (user decision, 2026-11-28): the 24 h soak is the last test,
because any code change invalidates it and it should run once, on a frozen build.
  1. Short tests that could still change code: routine lateness (synth `--lag-fraction 0.33`,
     0.5–2 s; back-fill exact, SSDB time per update < 10 ms with many small dirty ranges) and the
     memory-budget run (a budget that binds H; cache within max(budget, lateness tolerance ×
     byte rate)).
  2. The remaining measurements and leftovers: subscription change → live data flowing; opening
     a 276-field session; wire bytes per sample by field type; disk-limited server; update-mode
     test in timer mode; 30 Hz Kst updates during heavy loads on the netem profiles; step 12.
     Also the manual remote kit and the interactive checklist (step 10).
  3. A **2–4 h shakedown soak** (faults every ~20 min) to test `soak.py`, the fault rotation over
     the real path and the bee restarts, and to catch early leaks or drift. From the laptop to bee
     at a time that suits the user, or from the dedicated client computer once it is ready.
  4. Freeze the code; the **24 h soak** from the dedicated client computer.
  5. Step 11 (`ssdb_rewrite_results.md`), then Phase 9.
  Status 2026-11-29: items 1 and 2 done (progress log, 2026-11-29 night entry) except the 30 Hz
  Kst runs on session files and netem (day entry); questions answered; `soak.py` written, not
  yet run. Was: items 1 and 2 done, with four
  questions for the user; item 3 next.
The user is setting up the dedicated client computer meanwhile.

10. **24 h soak over the internet** (spec §12.4, §12.6), plus the routine-lateness test, the manual
    remote kit and the interactive checklist (in `kst-plot/src/datasources/ssdb/test-kit/`, not
    created yet). **To be done in a new session** (user decision, 2026-11-28): the user runs
    lighter tests locally and from bee first, and sets up a **dedicated client computer** for the
    24 h run (not the development laptop). Plan as discussed with the user:
    - **Server, on bee** (`cbn@bee.astro.utoronto.ca`, Ubuntu 24.04, 8 cores, 31 GB; inbound
      47123, 52345 and 61234 open, PCP uses 4330 and 44321–44323): the new `database` at its
      **default sync period** (decision of 2026-11-27, so the known fsync stall shows; report it,
      it is out of scope), disk store in `~/ssdb-phase8-store`, port 47123; `ssdb-synth` heavy mix,
      1 h backfill, `--lag-fraction 0.33` with 0.5–2 s lag (routine lateness).
    - **Clients, on the dedicated computer**, over the real internet path (a real case-3
      endpoint): probe A, heavy session, direct, 1 h count-from-end window; probe B, light session
      with means, through `ssh -L` kept up by autossh; the real Kst offscreen, heavy session, with
      `SSDB_TIMING`.
    - **Faults** about every 45 min in rotation: client sleep (SIGSTOP 30 s, then the resume
      event), Reload, database stop and restart on bee over ssh (SIGTERM and `kill -9`
      alternately), the tunnel killed and replaced by autossh, the Kst process restarted (cached
      field list).
    - **Measured:** RSS each minute (probes, Kst; database and synth over ssh); exact verify every
      5 min (writes lost at database stops excluded, as `faults.py` does); frame latency;
      disconnects and reconnect times per fault; the client's late and out-of-order counters;
      Kst's SSDB time per update.
    - **Pass:** RSS flat after warm-up (hour 2 vs hour 24 within ~±10%, no trend); 0 wrong values
      outside the lost spans in every verify; each fault recovered within the §10.2 times; no
      crash; late providers' data correct after back-fill.
    - **Decided (user, 2026-11-29):** the code goes to bee and the client computer by rsync of
      the working trees (no commit needed; the 24 h soak's frozen build is an rsync snapshot);
      heavy mix for the 2–4 h shakedown, the 24 h mix decided after checking bee's disk; the
      database restarted about every 3 h (SIGTERM and `kill -9` alternately); fsync-stall
      latency spikes reported (time and size), not failed.
    - Write `ssdb-test/soak.py` (orchestrator; reuse `faults.py` helpers and the probe's
      `exclude`/`dump` commands) with a summary at the end.
11. `ssdb_rewrite_results.md` against §12.3; progress log. Any change to a default or design rule
    is asked first.
12. Smaller items left over (progress log, "Open items"): revive the old `tests/regressions/
    testssdb*` against a C API stub; script the §12.4 "disk-limited server doesn't inflate the
    window" check; Kst timer mode in the update-mode test; rerun the `steps` scenario after the
    mean-series exemption.

Tell the user before starting or stopping any long run.
- **Tunable overrides:** add env-var (or CLI) overrides for the `tunables.rs` constants in the
  server and client, so netem runs can tune without rebuilding.
- **Synthetic contributor** (cmd-tlm crate `ssdb-synth`, **already exists** since Phase 7; extend
  as needed):
  - 1400 fields (mostly 5 Hz, 24 at 500 Hz, 6 at 1000 Hz);
  - irregular timestamps;
  - configurable lag on a subset;
  - matrices;
  - deterministic seeds.
- **Network and fault scripts:**
  - netem plus namespace profiles for cases 1–4, direct and via `ssh -L` (needs root);
  - scripted rows of the §10.2 fault table;
  - flow-control, live-share, slow-link, step-change and overload tests (degraded mode until
    2026-11-28);
  - instrumentation for latency, link fill and per-update GUI cost.
- **Long-running and multi-session:**
  - the 24 h soak script for the university server;
  - several sessions and databases.
- **Kits:** a manual remote-test kit (server scripts, a session file with a link-scalar label,
  checklist, logs to capture) and an interactive checklist.
- Record results against the §12.3 targets. Tune the §14 defaults only if the measurements justify
  it.

### Phase 9 — Wrap-up
- Delete the "Working on this project" box from the spec.
- Final progress log.

Packaging and version updates are **not** part of this project: the user does them in a separate
session. Reminder for that session (also in the progress log): the kst deb's
`Provides: kst-datasource-abi-N` must become **4** (`KST_DATASOURCE_IID` is now
`com.kst.DataSourcePluginInterface/4`), and the kst-ssdb deb needs the new build dependency
zstd-sys (bundled C; a C compiler suffices) plus, optionally, Qt6 DBus.

## Verification (overall)
- **Rust:** `cargo test --workspace` in `ss/cmd-tlm`, including property, fuzz and in-process
  server integration tests. The existing telemetry tests and dirwriter must be unchanged and
  passing.
- **Kst:**
  - `cmake -DKST_BUILD_TESTS=ON` and run the tests (dirfile skip-alignment regression, SSDB adapter
    tests);
  - build the plugin;
  - run it with `QT_QPA_PLATFORM=offscreen` against a local server plus `ssdb-synth`.
- **End to end:**
  - the Phase 8 netem profiles meet the §12.3 table;
  - the fault table rows pass;
  - the interactive checklist is run with the user.
