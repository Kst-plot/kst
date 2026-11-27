# SSDB rewrite — progress log

Plan: `ssdb_rewrite_plan.md`. Spec: `ssdb_rewrite_for_latent_links.md`.
Branch in both repos (kst-plot, ss/cmd-tlm): `ssdb-server-claude`.

## Phase status

| Phase | Description | Status |
|---|---|---|
| 0 | Preliminary checks (§14) → `ssdb_rewrite_checks.md` | done |
| 1 | Shared foundations (grid, codec, thin, decimate, proto) | done |
| 2 | Server storage and accept changes | done |
| 3 | Server subscriber protocol handler | done |
| 4 | Client library | done |
| 5 | `telemetry_c` API | done |
| 6 | Kst core changes | done |
| 7 | Plugin rewrite | done |
| 8 | Test harness and acceptance | not started |
| 9 | Wrap-up | not started |

## Session log

- 2026-11-26: Plan written and approved. No code changes yet.
- 2026-11-26: Phase 0 done; results in `ssdb_rewrite_checks.md`.
  - Preceding-sample lookup: binary search, no lookback depth needed.
  - Found an existing restart bug (last chunk read without samples).
  - Existing reader is CPU-bound (14 MB/s/thread) against 900 MB/s for bulk
    decode.
  - Plan Phase 2 updated: restart fix, bulk decoder, preceding-sample design.
  - §12.3 baseline definition confirmed by the user (see checks file).
  - The bench crate is throwaway, in the session scratchpad (not in either repo).
- 2026-11-26: Phase 1 done (cmd-tlm, `telemetry/src/subscriber/`).
  - Modules: `grid`, `codec`, `stream_compress`, `thin`, `decimate`, `proto`,
    `tunables`, `reference`. 31 tests (unit + proptest), all passing.
  - `Registration::Subscriber { version, name }` appended. For now the server
    logs and drops such connections, exactly as an old server does.
  - Compressor chosen by benchmark (`telemetry/examples/subscriber_codec_bench.rs`):
    **zstd level 1, streaming, window 2^20**. Against LZ4 linked frames:
    0.28× vs 0.35× of raw on 20 ms live batches, 0.22× vs 0.23× on history.
    Compression ≥ 550 MB/s. LZ4 dependency removed. zstd-sys bundles its C
    source, so packaging needs only a C compiler.
  - Protocol design choices (within the spec):
    - client-chosen `SubId`/`ReqId`, so FieldList + Subscribe pipeline with the
      registration;
    - server-assigned `MetaId` defined in the message that first uses it;
    - `Subscribed.latest` is an uncompressed codec payload;
    - live batches use one zstd stream per connection; each history request
      has its own stream.
  - Workspace tests: everything passes except 10 `commands_lib` tests and the
    `telemetry` doctest at `database.rs:13`, which fail identically on a clean
    HEAD (pre-existing).
  - Kst `datasource_ssdb` still builds and links against the new
    `libtelemetry_c.a`.
- 2026-11-26: Phase 2 done (cmd-tlm).
  - Metadata identity includes `gain_off` and `rate` (bit patterns); `PartialEq`
    is now field-wise, not hash equality (`timed.rs`).
  - Restart bug fixed: the last chunk seeded into RAM is read with its samples
    (`get_last_chunk(with_samples)`).
  - Live tail (`diskstore/live.rs`): per-field write sequence number, a 5 s ring
    of batches fed in the writer's sample path, the field's last sample, its
    max sample time and its first sample time.
  - Range reader (`diskstore/range.rs`): bulk chunk decode, `read_range(t0,t1]`,
    `preceding(t)` (Sample / NoneExists / NotReadable), `first_after(t)`.
    Disk is read only before the first RAM chunk of one snapshot; the active
    file's index is re-read as it grows.
  - Server latest time: an `AtomicI64` max of sample times, seeded at startup
    from each field's last chunk and raised on every write
    (`Database::latest_sample_time`).
  - Database id: `ssdb_database_id` UUID file in the data root, created on the
    first start.
  - Accept loop: each socket goes to its own thread before its registration is
    read; poll every 10 ms (was 500 ms); one dual-stack `[::]` listener with an
    IPv4-only fallback.
  - Consumers: progress-based send timeout (`SEND_STALL_TIMEOUT`, 10 s write
    timeout on the socket).
  - Incidental fixes: `--min-chunk-age` is now passed through by the `database`
    binary (Phase 0 misdiagnosed it as unused inside telemetry); fixed the
    doctest; fixed the `--debug` trace `unwrap` panic.
  - Tests: 77 telemetry lib tests pass. Workspace failures are only the 10
    pre-existing `commands_lib` ones. dirwriter run end to end against the new
    `database` binary with a contributor: dirfile written, no errors.
  - Not tested automatically: the consumer send timeout (needs a stalled
    reader with full socket buffers; covered in Phase 8 fault tests).
- 2026-11-26/27: Phase 3 done (cmd-tlm, `telemetry/src/subscriber/server/`).
  - `serve()` is called from `handle_client` for `Registration::Subscriber`. It
    runs a reader thread (forwards client messages over a channel) and does all
    writes on the connection thread.
  - Live: tail-cursor push every min(20 ms, update/2); incremental thinning
    (raw flushes the newest sample each interval; point never flushes early);
    block means sent on the field's next block; matrices rate-limited to one
    per update period; frame-advance batches for quiet clients; gap recovery
    from storage.
  - History: newest-first chunks with adaptive span; block-aligned for
    decimated fields; per-chunk preceding value; trim (empty final chunk) and
    cancel; one zstd stream per request. Rule: all fields of one request share
    one decimation.
  - Flow control (`flow.rs`): RTT_min from tiny messages; R and R_h; window and
    chunk sizing; history waits for the first round trip; overload → drain →
    degrade/resume, with recovery hysteresis.
  - **Deviations from the spec, found by simulation (to confirm with netem in
    Phase 8):**
    1. Chunk floor 4 kB, not 8 kB (`tunables::CHUNK_MIN_BYTES`). A chunk counts
       against the window until its receipt arrives, including its own
       transmission time, so a full link needs bandwidth × Q_ALLOW ≥ 2 chunks,
       not 1 as §7.4 says. 8 kB fills only ~45% at 0.3 Mbit/s; 4 kB fills
       ≥ 99% at 0.2–0.5 Mbit/s.
    2. The overload "drain" ends when all queued history is receipted (not only
       at the estimated time). The keep/degrade decision then waits for the
       round trip of a tiny message sent *after* the drain (at most 5 s more).
       Without this, the 256 kB start window on a slow link (≈7 s of queue at
       0.3 Mbit/s) caused a false degraded mode.
    3. The start-of-load seed is applied once RTT_min is known; W restarts at
       W_START (the seed only sizes the first chunks).
  - Known start-of-load transient: the fixed 256 kB start window queues about
    7 s at 0.3 Mbit/s, so live latency is high for the first seconds of a load
    on such a link. As specified; flagged for Phase 8 tuning.
  - Tests: 8 flow-simulation tests (NZ link full with ≈Q_ALLOW queueing; half
    live share; LAN; 0.3 Mbit/s; overload/hysteresis; stalled link) and 14
    end-to-end tests with a real server and contributor. The end-to-end tests
    cover: latest value on subscribe; push only for subscribed fields; latency
    < 200 ms on localhost; lossless live thinning; history vs the reference
    with no NaN at chunk boundaries; mean/point virtual fields vs the
    reference; live means only for complete blocks; receipt gating and the
    window cap; trim; native types and gain per run; dead-client drop at
    ~10 s; frame advances for quiet clients; matrix rate limit.
  - Not covered by automatic tests: degraded-batch marking end to end (needs
    netem, Phase 8).
- 2026-11-27: Phase 4 done (cmd-tlm, `telemetry/src/subscriber/client/`).
  - `Client` API: register/update/unregister vector and matrix consumers;
    `read_vector` (memory only, NaN where unknown); `dirty_ranges(id, since)`;
    `read_matrix`; frame count; status and link scalars; `network_changed`;
    `reset` (Reload); `set_update_period`; a notifier callback, coalesced
    until `acknowledge`.
  - Cache (`cache.rs`): series per (field, spf, decimation+phase), physical
    f64; means placed at their block time; one ZOH read rule. Coverage
    intervals drive history planning. Consumers have per-consumer serials and
    "handed over" sets; data older than the live window H is evicted once
    every consumer has it (a re-read of evicted data re-fetches it). Matrices
    follow the latest ≤ the exposed frame boundary.
  - Network thread (`conn.rs`):
    - DNS plus try-all-addresses; handshake within 5 s;
    - failures classified as refused / closed during handshake / timeout /
      old server (probe with `Consumer` + `LatestTime`) / refused by server;
    - backoff 0.5–5 s with jitter, reset only after a handshake;
    - any-bytes liveness (counting reader, 5 s); receipts every update/2, with
      history chunks receipted at once; progress messages every 1 s;
    - planner every 100 ms or on consumer change: subscribe/unsubscribe the
      live set; group missing intervals into few history requests; trim and
      cancel;
    - degraded ranges remove coverage, so they are refilled;
    - on reconnect: same db id → resume (live coverage ended at each field's
      last received sample, so the gap is fetched); different db id →
      automatic reset with a STATUS reason.
  - `probe()` for the data wizard: field list within a budget, no old-server
    check.
  - Server fixes found while doing this:
    - **History reads now merge the live tail** (`RangeReader`). Snapshots lag
      writes by up to 200 ms, so a history chunk could miss recent samples yet
      be counted as complete coverage.
    - The field list falls back to the writer's metadata for a field whose
      snapshot is not yet published (new fields were missing from the list).
  - Tests: 117 telemetry lib tests pass (run 3× for flakiness). Client
    end-to-end tests: history and live vs the reference; dirty ranges;
    decimated mean from history; restart → resume + gap fill; different
    database → reset; refused / closed / timeout / old server classified;
    probe; live and fixed-frame matrices with gain applied.
  - Not yet exercised: `network_changed` and sleep/resume hooks (used by the
    plugin), the cache budget binding, degraded refill end to end. All are for
    Phase 8.
- 2026-11-27: Phase 5 done (cmd-tlm, `telemetry_c/src/subscriber.rs`; header
  regenerated into `telemetry_c/c/flightapi.h` by cbindgen).
  - Functions:
    - lifecycle: `ssdb_client_new` (never blocks), `ssdb_client_free`;
    - notifications: `ssdb_set_notifier`, `ssdb_acknowledge`;
    - `ssdb_frame_count`, `ssdb_serial`;
    - field list: `ssdb_get_field_list`, `ssdb_field_list_free`;
    - `ssdb_probe` (wizard, within a budget, `SSDB_PROBE_*` codes);
    - consumers: `ssdb_register_vector`, `ssdb_update_vector`,
      `ssdb_register_matrix`, `ssdb_update_matrix`, `ssdb_unregister`;
    - reads: `ssdb_read_vector`, `ssdb_dirty_ranges`, `ssdb_read_matrix`,
      `ssdb_matrix_free`, `ssdb_matrix_version`;
    - status: `ssdb_get_status`, `ssdb_status_text`;
    - `ssdb_set_update_period`, `ssdb_network_changed`, `ssdb_reset`.
  - Explicit status codes; library-owned buffers have their own free; panics are
    caught at the boundary; background errors go through status and the
    notifier; thread-safety documented (any thread, except free).
  - The function is named `ssdb_get_field_list`: in C++, a function
    `ssdb_field_list` clashes with the struct typedef of the same name.
  - Tests: an end-to-end test through the C entry points against a real server;
    15 telemetry_c tests pass. Miri (installed the nightly `miri` component)
    runs clean on the buffer allocation and free paths. Miri cannot run the
    network paths; those get ASan/valgrind with the plugin in Phase 7.
  - The existing Kst plugin still compiles and links against the new header
    and static library.
- 2026-11-27: Phase 6 done (kst-plot).
  - `DataSource` (`src/libkst/datasource.h`):
    - `startUpdating` is virtual;
    - new optional virtuals: `registerVectorConsumer(VectorConsumer)`,
      `registerMatrixConsumer(field, frame)`, `unregisterConsumer`,
      `dirtySerial`, `dirtyFrameRanges(id, since, &serial)`,
      `readDecimated(id, field, out, firstFrame, n, skip, mean)`,
      `loadProgress()`.
    - The defaults keep existing datasources unchanged (register returns 0 →
      nothing else is used).
  - `KST_DATASOURCE_IID` bumped to `/4`. **Packaging note for Phase 9:** the
    kst deb's `Provides: kst-datasource-abi-N` must become 4;
    cmd-tlm/packaging/kst-ssdb/build.sh derives the dependency from the IID.
  - `DataVector`:
    - registers as a consumer on update; re-registers with a full re-read when
      its definition changes; unregisters on destruction (Purge) and on a
      source change;
    - re-reads dirty frame ranges in place after the normal read;
    - uses `readDecimated` for skip/boxcar when supported.
  - **Skip alignment fix (all datasources):** a count-from-end skip vector ends
    at the last complete block boundary `floor(fc/N)·N` and starts N × outputs
    earlier; other modes use `std::floor` for the frame count.
  - `DataMatrix`: registers as a consumer (frame < 0 = last frame), re-registers
    when its frame changes, unregisters on destruction. Matrices are still
    fully re-read when the source reports Updated (enough for §9 item 5).
  - Test build: `-DKST_BUILD_TESTS=ON` adds `tests/core`
    (`testdatavectorstreaming`, run from `build/bin` with ctest). 9 tests pass:
    - count-from-end skip alignment (point and mean, legacy and decimated
      reads) with an in-process growing source;
    - the same with a real growing dirfile through the dirfile plugin;
    - consumer lifecycle;
    - multi-consumer dirty-range re-reads.
    The alignment tests fail with the old code and pass with the fix
    (checked by reverting it temporarily).
  - The whole Kst tree, all plugins included, rebuilds cleanly.
  - Session load with the server down is handled in the plugin (Phase 7): the
    new source is always valid and never blocks.
- 2026-11-27: Phase 7 done (kst-plot `src/datasources/ssdb/`; cmd-tlm
  `ssdb-synth`). **Session stopped here at the user's request; Phase 8 not
  started.**
  - Plugin rewritten as a thin adapter over the `ssdb_*` C API:
    - vectors, matrices and synthetic `INDEX`/`TIME`; scalars `FRAMES`,
      `CONNECTED`, `QUEUE_DELAY`, `LINK_RATE`, `THROUGHPUT`, `RTT`; strings
      `FILE`, `STATUS`;
    - the consumer API of Phase 6 (registration, dirty ranges, decimated
      reads, load progress);
    - matrices: the latest matrix at or before the frame boundary, cached by
      version.
  - Updates: File mode by default with no file watcher (`startUpdating` and
    `setUpdateType` overridden). The client notifier posts a queued call that
    runs `UpdateManager::doUpdates`; it is coalesced by
    `ssdb_acknowledge` at the start of each update. Link scalars refresh about
    once a second.
  - The source is always valid. A session opened with the server down loads
    disconnected and fills in later. The field list is cached in QSettings
    (`SSDB/<addr>/fields`) so offline loads know each field's spf.
  - Config dialog: frame rate (mHz, 3 decimals; a change resets the source)
    and cache budget (MB; applies on reload). Settings and session use
    `frameRateMilliHz` and `cacheBudgetMb`; a legacy `frameRateHz` is rounded;
    `endDelayMs`/`repairWindowMs` are ignored.
  - Wizard: the prepared path probes via `ssdb_probe` within the 5 s budget.
    Dialog field lists probe with a 5 s budget, as before.
  - Network hooks: `QNetworkInformation` reachability/medium changes and
    logind `PrepareForSleep` (when Qt DBus is found at build time) →
    `ssdb_network_changed`.
  - The `localhost` → 127.0.0.1 mapping is removed (the client tries every
    address; the server is dual-stack). Side effect: settings saved under
    "127.0.0.1:port" are not found for "localhost:port".
  - README rewritten.
  - New cmd-tlm crate `ssdb-synth`: a deterministic synthetic contributor
    (default heavy mix, 1402 fields; backfill, lag, jitter, matrices). Pulled
    forward from Phase 8.
  - Test `tests/core/testssdbsource` (real `database` + `ssdb-synth`; 5 tests,
    pass 3× in a row):
    - exact values for raw 5 Hz and 500 Hz vectors, a boxcar vector and a live
      matrix, over history and live;
    - the vectors follow the end of data;
    - notifications drive updates in file mode;
    - a session with the server down loads, then connects;
    - session attributes, including legacy-rate rounding.
    The old `tests/regressions/testssdb*` (written against the old API) were
    not revived; this test replaces them.
  - **Bugs found and fixed in the Rust code while testing the plugin:**
    1. Coverage of decimated series now ends on a block boundary (a history
       range ending mid-block has a partial final mean), and the server snaps a
       decimated request's start to a block boundary. Before, a later request
       could overwrite a block with a second partial mean.
    2. Block means completed while prefilling a new mean subscription were
       dropped (if data arrived during the subscribe); they are now sent with
       the first batch. Found by an intermittent missing block; 60/60 runs
       clean after the fix.
  - Spec-conformant behaviour noted in the client test: a field that stops
    writing never gets its final decimated block pushed live (§5.4).
  - Totals: telemetry 118, telemetry_c 15, Kst core 9 and plugin 5 tests pass.
    The 10 `commands_lib` failures are pre-existing.

## Decisions made without asking (review before Phase 8)
- Phase 3: chunk floor changed 8 kB → 4 kB, and the overload drain/decision
  logic was refined (details in the Phase 3 entry). Both were found by flow
  simulation, and both change values or rules stated in §7.4/§7.6. §14 lists
  the chunk floor as a tunable to confirm by testing, but per the spec's
  working rules these deviations should be confirmed by the user.
- Protocol rule: all fields of one history request share one decimation
  (Phase 3).
- The localhost mapping removal, and the settings-key side effect (Phase 7).
- Nothing is committed in either repo.
