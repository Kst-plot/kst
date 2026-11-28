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
| 8 | Test harness and acceptance | in progress |
| 9 | Wrap-up (spec box removal, final log; packaging is separate) | not started |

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

- 2026-11-27: Phase 8 started. Plan approved; profiles and judging rules added to spec §12.1.
  - bee checked: Ubuntu 24.04.5, 8 cores, 31 GB, rustc 1.100; inbound high ports 47123, 52345
    and 61234 reachable from home. PCP listens on 4330 and 44321–44323; avoid those.
  - `cmd-tlm/ssdb-test/ssdb-netem` written (root wrapper; the user installs it).
  - Step 1 done: `tunables::Tunables` and `tunables::get()`, with `SSDB_TUNE_<NAME>` env
    overrides (durations `_MS`). They are read eagerly by `Database::start_thread_with_handler`
    and `Client::new`; overrides are logged; an unknown name or bad value panics.
    `DRAIN_DECISION_WAIT` moved into `tunables.rs` (`FlowConfig::drain_decision_wait`).
    121 telemetry and 15 telemetry_c tests pass.
  - **Bug found and fixed (client cache):** a history chunk's final block may be partial
    (§5.4: the newest chunk ends at the server's latest time). `apply_run` inserted it
    unconditionally, so a stale partial mean could replace a complete mean that live push had
    already delivered. Coverage excludes that block, so nothing repaired it.
    - Seen as an intermittent `count_from_end_boxcar_has_only_complete_blocks` failure under
      load (about 1 in 8 full-suite runs; 2/36 in a 12-way parallel stress run).
    - Fix: `Cache::apply_history_run(…, chunk_end)`. A block extending past `chunk_end` is
      provisional: it is inserted only if the series has no value for that block yet, and a
      complete value still replaces it.
    - New unit test `partial_history_block_never_replaces_a_complete_one`; it fails without the
      fix. Stress run 0/72 after the fix; 122 telemetry tests pass 3× in a row.
  - Step 2 done (`ssdb-synth`):
    - formulas moved into a library (`ssdb-synth/src/lib.rs`: `Manifest`, `FieldDef::samples`)
      shared with the probe, with exact integer index arithmetic (f64 resolves only ~256 ns at
      epoch scale);
    - new modes: `--bursts` (irregular timestamps), `--meta-fields`/`--meta-period` (gain-only,
      then rate-only metadata changes at fixed absolute times; own connection that reconnects,
      on its own thread), `--seed`, lag spread `--lag-ms`…`--lag-max-ms` on a hashed subset,
      `--manifest`, `--ready-file`, write statistics.
  - Step 3 (`ssdb-probe`, new crate) built: a Kst-like update loop (file or timer mode) that logs
    JSONL. It records frame-count latency and data latency (only for frames available after
    start), per-update SSDB time, link scalars and RSS, and runs exact `--verify` against the
    synth formulas. It takes stdin commands (network_changed, reset, add/remove, mark).
    `Client::bytes_received()` added.
  - **Existing server bug found (storage, predates the rewrite):** `complete_chunk_checked`
    closes a chunk when `now − first sample time ≥ min_chunk_age` (1 s). A field whose samples
    arrive more than 1 s late therefore closes a chunk on every write: 200 chunks/s at a 5 ms
    contributor tick. Example: 4848 chunks in ~85 s for `med_0000` (1.4 s late) against 185 for
    an on-time field. Every completion prunes, and every publish clones, a list of up to 60 s
    of chunks, so the database's CPU climbs to 100% within ~25 s with no subscriber connected.
    Observed effects:
    - frame-count latency drifts by seconds (the subscriber thread starves);
    - lagged fields lose late samples in the client cache (20–40 exact mismatches per verify);
      this is a second, still unexplained bug that shows only under this overload.
    - With `--min-chunk-age 3` (above the 2 s lag) the same run is clean: 0 mismatches, frame
      latency p50 72 ms / p95 103 ms on localhost at a 5 Hz update rate.
    - **Fixed (approved by the user):** `complete_chunk_checked` now completes a chunk when it
      has been *open* for `min_chunk_age_in_ram` (wall clock, `current_opened`), or its samples
      *span* that much (`current_max_ts − first`). On-time fields are unchanged. Late fields get
      normal ~1 s chunks (about 100 for every field in the same run). A fast backfill gets chunks
      of about 1–2 s of data, instead of one per write.
      - Tests: `late_samples_do_not_complete_a_chunk_per_write` (fails with "92 chunks
        completed early" under the old rule) and `fast_backfill_is_chunked_by_sample_time`.
      - The range-reader test helper `build()` relied on the old rule to get one chunk per
        write; it now sets `min_chunk_age_in_ram = 0` explicitly.
  - **The "missing samples" were late data, not loss.** Under the overload, data reached the
    client 7–10 s late while the frame count stayed on time, so the verifier (5 s margin) saw
    not-yet-arrived values. Proof: old chunk rule + overload, synth stopped, server allowed to
    drain → 0 mismatches (probe `cap NS` command).
  - **Genuine loss path found and fixed (live tail):** the tail pruned by age only, but storage
    readers see a snapshot published at most every 200 ms (later when the writer is busy). A
    sample that had left the tail before any snapshot held it was invisible to gap recovery,
    `RangeReader::read_range`, `preceding` and `first_after`.
    - Reproduced by forcing gap recovery (`SSDB_TUNE_LIVE_TAIL_RETENTION_MS=1`): 20 000–60 000
      wrong values per verify.
    - Fix: `LiveTail::mark_published` (called by `TimeSeriesWriter::publish`); the tail never
      prunes a batch beyond the last published sequence number. Same run → 0 mismatches.
      `retention_gives_gap` updated to check both cases.
  - Probe: decimated means are compared within 8 ulp (`mean_ulp` count in verify events).
    The server and client average raw values and apply gain after (`mean(raw)·g + o`), while
    the reference averages physical values; they differ in the last bits (~35 of 217 000
    values per verify). Everything else is compared exactly. `bad_ranges` (contiguous bad
    outputs per vector) added to verify events.
  - Localhost, 5 Hz update, light session + bursts/meta/lag mix, after both fixes: 0 mismatches
    over 4 verifies; frame latency p95 103–214 ms (target ≤ 250 ms: update period + 50 ms).
  - Regression: cmd-tlm workspace (only the 10 pre-existing `commands_lib` failures), telemetry
    124, telemetry_c 15, ssdb-synth 2, Kst core 9 and plugin 5 tests pass.
  - **Clock-offset case (user request):** the old chunk rule compared a time tag with the
    server's clock, so a contributor whose clock is behind floods chunks exactly like a late
    one. `ssdb-synth --clock-offset-ms N` (signed) and `--prefix P` (several instances on one
    database) added; the probe takes several `--manifest` files.
    - Scenario: on-time, 3 s behind and 3 s ahead contributors on one database (scratchpad
      `bin/skew.sh`, to move into `ssdb-test/`).
    - Fixed server: every contributor gets 62–71 chunks per field; 0 mismatches over 4 verifies
      (up to 411 000 values).
    - Old rule: the behind contributor's 500 Hz and 1 kHz fields get 5116 chunks and up to
      17 266 values arrive late; the ahead contributor is fine (chunks close once the server
      clock passes first tag + 1 s).
    - The frame count runs ~2.85 s ahead of wall time with the ahead contributor, as §5.2
      specifies (not repaired). On-time fields then show their newest ~3 s as held values until
      the data arrives; their data still appeared within 144 ms (p50) of its time tags.
  - Step 4 (read-rate bench): `telemetry/src/subscriber/server/bench.rs`, an `#[ignore]`d
    in-crate test, run with `SSDB_BENCH_ROOT=<store> cargo test --release -p telemetry --lib
    read_rate_bench -- --ignored --nocapture` (optional `SSDB_BENCH_SPAN_S`,
    `SSDB_BENCH_WINDOW_S`, `SSDB_BENCH_PREFIX`).
    - (A) decode + thinning (the §12.3 denominator);
    - (B) the server's own `HistReq` chunk preparation (read, thin, encode, zstd).
  - Heavy store `~/ssdb-phase8-store/heavy-1h`: 1402 fields × 1 h, 89.5 M samples, 1.2 GB,
    built in 674 s with `--disk-sync-period 600`. With the default 5 s sync period the backfill
    is fsync-bound (≈280 fdatasync pairs/s for 1402 fields): ~3 h projected.
    - Open item: check that the live heavy load keeps up on a real disk at the default sync
      period.
  - **Results, warm cache (this machine, ext4 on SSD):**
    - (A) **5.3 Msamples/s**; cold cache (after `ssdb-netem drop-caches`) 3.6 Msamples/s;
    - (B) 5.0 Msamples/s warm, 4.9 cold.
    - Per kind (A): 5 Hz fields **1.5 Msamples/s** (9 samples/chunk); 500 Hz 40.5; 1 kHz 43.0.
      95% of the time is in `read_range`.
    - About **6.6 µs per chunk** of fixed overhead: one pread per chunk, a postcard metadata
      decode with strings per chunk, a PathBuf clone and up to 32 PathBuf compares for the
      chunk cache, several allocations, and a deep metadata compare in `push_run`. Small
      chunks of slow fields dominate (1370 fields × 1800 chunks/h).
    - Phase 0's 82 Msamples/s bulk decode was for a store dominated by fast fields, which hid
      this.
    - Synthetic counter values compress to 0.01–0.04 payload bytes per sample, so wire
      bytes/sample needs noisy data. Proposed: synth `--noise-bits`.
    - The user approved optimising the range reader first, and adding `--noise-bits`.
  - **Range reader optimised** (`diskstore/range.rs`; readers other than the subscriber's are
    untouched):
    - the active file's index is re-read at most once per public call (a generation counter),
      not on every chunk access (it cost 2 fstat calls each time);
    - read-ahead buffer per file (≥ 64 kB per pread; data files are append-only, so buffered
      bytes stay valid);
    - chunk metadata decoded once and reused while its bytes repeat (shared `Arc`, so
      `push_run` merges by pointer);
    - chunk cache keyed by `files` index instead of PathBuf;
    - no index list for chunks entirely inside the range.
    - Tried and reverted (no gain): caching path→slot per snapshot.
    - Callgrind: the rest is ~8k instructions per chunk spread over allocations and lookups, so
      further gains need restructuring. Not pursued.
  - **Baseline (§12.3 denominator), heavy store, this machine:**
    - (A) decode + thinning: **13.8 Msamples/s warm**, **7.1 cold** (was 5.3 / 3.6);
    - (B) full history preparation: 12.4 Msamples/s warm (was 5.0).
    - Per kind (A): 5 Hz 4.4 (was 1.5; 5.4 with 1 h windows); 500 Hz 54.4 (was 40.5).
    - Measure again on bee for the bee runs.
  - **`ssdb-synth --noise-bits N`:** deterministic integer noise in [0, 2^N) on every raw value
    except matrices (`FieldDef::noise`; values stay exact). Mixed run with `--noise-bits 8`:
    0 mismatches. The probe's mean tolerance is now relative 1e-12, because block means of
    1000 samples differ from the reference by ~11 ulp.
  - History payload bytes per sample (bench B, 10 min store), `--noise-bits 0` / `8`:
    - 5 Hz f64: 0.01 / 1.54;
    - 500 Hz u16: 0.00 / 1.28;
    - 1 kHz f32: 0.01 / 1.49;
    - 8×8 u16 matrices: 0.79 / 0.73 bytes per matrix (no noise on matrices).
  - Regression after these changes: telemetry 124, telemetry_c 15, ssdb-synth 3, Kst core 9 and
    plugin 5 tests pass.
  - **Live heavy load on a real disk (NVMe, ext4, `/home`), default 5 s sync: the server does
    not keep up.**
    - The writer fdatasyncs each field's .dat and .idx at most every 5 s, synchronously on the
      contributor's connection thread. That is ≈ 560 fdatasync/s for 1402 fields.
    - This code predates the rewrite (commit 0f9d622); packaging sets no override.
    - 60–120 s runs (`~/ssdb-phase8-store/livecheck`, `diskcheck-*`; script `bin/diskcheck.sh`):
      - 1 connection, 5 s sync: synth writes blocked up to 35 s; frame latency p50 28 s, p95
        46 s; 19% of database thread samples in D state;
      - 4 connections, 5 s sync: synth never blocked, but frame latency p50 0.8 s, p95 8.2 s;
      - 1 connection, `--disk-sync-period 30`: p50 0.18 s, but p95 10.9 s (a sync storm of all
        2800 files every 30 s).
      - All runs verify exactly once the data arrives (it is late, not lost).
    - **Asked the user**: move syncing off the ingest thread (server change), or run the tests
      on tmpfs / with a very long sync period and document the limit.
  - Step 5 started: `ssdb-test/profiles.py` (profile table: one-way delay/jitter, rate, queue
    limit, loss; GE `ge:0.5:20:100:0` ≈ 2.4% in bursts of ~5 packets) and `ssdb-test/run.py`
    (`profile-check`: ping + single-stream iperf3 both directions; results in
    `~/ssdb-phase8-results/`).
  - Profile check (iperf3 down, Mbit/s): case1-veth 3259; case2-lan 191 (96%, 0 retransmits:
    jitter does not reorder); case3-uoft 35.2 (35% of the netem rate, loss-limited, which is
    why iperf3 is the fill denominator); case4-clean 2.87 (96%); slow-clean 0.288 (96%). RTTs as
    configured.
    - The bursty profiles failed in the wrapper: in the `ge:` loss branch, `num`'s own `=~`
      overwrote `BASH_REMATCH`. Fixed in the repo copy; the user reinstalled it (matches the
      repo).
    - Bursty profiles (iperf3 down): nz-hotel 2.34 Mbit/s (78% of the netem rate, 91
      retransmits), starlink 2.06 (21%, 181 retransmits), slow-bursty 0.288 (96%). RTTs as
      configured.
  - User: typical live data reaches the database at ~1 Mbit/s; the interest is history read
    speed while reading live data efficiently. The synth heavy mix stores ≈ 2.4 Mbit/s of raw
    bytes (≈ 2.4× typical). The fsync stall depends on the number of fields (2 files each), not
    on the data rate.
  - **Decision (user, 2026-11-27): option (b).**
    - Local Phase 8 runs isolate ingest: disk stores with `--disk-sync-period 3600` (or tmpfs).
      History is still read from disk, warm and cold.
    - On bee: one check with default settings, and the 24 h soak with the default sync period.
    - The fsync stall is a real database issue (never before tested with a full experiment's
      fields). **The user will take it on separately, next; it is not part of this project.**
      Write-up for that session: `cmd-tlm/telemetry/INGEST_SYNC_ISSUE.md`.
  - Committed: cmd-tlm `45dbe69`, kst-plot `3a09d13f` (user request).
  - Step 5 scenarios in `ssdb-test/run.py`:
    - `server up|down|status`: database + synth in the namespace, kept running between
      scenarios. Default: heavy mix on disk, 1 h backfill, 8 noise bits, sync period 86400 s.
      I chose that over the agreed 3600 s so that no hourly sync storm lands inside a run
      (the intent of decision (b)).
    - `latency [PROFILE …] [--via direct|ssh]`: per profile, iperf3 down, then idle latency
      (light session, 60 s, from 5 s after the fill), then a heavy-session history load
      (cold and warm on cases 1–3). It reports latency during and after the load, load time,
      fill against iperf3 (whole load and steady state), samples/s against the in-process bench
      on the same fields and span, q, degraded mode and the exact verify.
    - `--via ssh`: an unprivileged sshd in the namespace (test keys in
      `~/ssdb-phase8-results/sshd`) and `ssh -L` for the probe and iperf3.
    - Probe: the `filled` event gives the stored samples loaded, the `start` event lists the
      fields, and the final verify retries NaN-only failures for 30 s. NaN can be a re-read of
      history evicted per §8, still being fetched again; wrong values count at once.
    - Bench: `SSDB_BENCH_FIELDS=<file>` restricts it to the session's fields.
  - Findings on the first runs (light server, tmpfs), each fixed:
    - **Cache byte rate counted history (client).** After a fast load, H fell from 400 s to
      170 s, the just-loaded history was evicted, and a re-read refetched 1.1 MB. **User
      decision: live bytes only.** Spec §8 updated, plus test
      `history_does_not_count_in_the_cache_byte_rate`.
    - **R_h seed averaged into the first measurements (server).** On 0.3 Mbit/s, R_h was still
      ≈ 200 kB/s 7 s into a load on a 35 kB/s link. Now the first measurement replaces the
      seed. Treated as a bug: the spec says the seed only sizes chunks.
    - **Slow-link start (user decision).** `W_START` went from 256 kB to 64 kB, and seeded
      chunks are capped at W_START ÷ 8. The old rule queued ≈ 7 s, and one 83 kB receipt in a
      0.5 s window read as 160 kB/s. Spec §7.4 and §14 updated.
    - **Degraded decision on a draining queue (user decision).** Degrade only if q is above
      LIVE_LIMIT and no longer falling: less than 50 ms over 0.5 s of fresh round trips,
      within the existing 5 s cap.
      - The user approved "fallen by less than ~10%". I used an absolute 50 ms per 0.5 s
        (0.1 s/s) instead: a relative 10% would misread a 2.5 s backlog draining at 0.5 s/s,
        i.e. live data at 50% of the link. **Tell the user.**
      - Spec §7.6 updated, plus test `draining_live_backlog_is_not_overload`.
    - **Refill request flood while degraded (client).** One request per degraded batch,
      ~14/s (254 in 18 s). The client now sends no history requests while degraded; on
      recovery, the gaps go out merged. Spec §7.6 updated (it already said "once the link has
      room").
    - Server test `history_waits_for_receipt_and_window_caps_unreceipted_bytes` now uses
      `W_START_BYTES`. Flow trace: `database -v` logs `ssdb_flow` once per rate period.
    - Result on slow-clean (light server, heavy session, 60 s window):
      - before the fixes: entered degraded mode, 254 pending requests, filled in 20.6 s;
      - after: never degraded, steady 0.26 Mbit/s (93% of iperf3), filled in 14.3 s,
        q max ≈ 2 s during the start transient, idle p95 350 ms (target 400), 0 bad.
    - Telemetry tests: 127 pass.
  - User: the absolute 50 ms rule is fine. The 86400 s sync period causes no RAM pressure:
    chunks reach the page cache at once, and the kernel writes back within 30 s.
  - Heavy server (1402 fields, 1 h backfill, disk) run 1: **synth died after the backfill.**
    The backfill loop fixed "now" at its start, so its 671 s became one 489 MB live write,
    which the database refused ("Invalid size"). Fixed: the backfill chases the current time
    to within 1 s. `run.py server up` now checks the synth is alive 5 s after ready, and
    `latency` checks the server before each profile.
  - Run 2: 1 h heavy loads (62M samples) never filled in 600 s. Profiled with `eu-stack`:
    `ssdb-test/ptraceable.py` and an unstripped build in `target/prof`, because perf is not
    allowed. Client fixes, all implementation (no spec change):
    - **Quadratic cache inserts.** Each chunk's `preceding` sample lies inside the next,
      older chunk, so nearly every chunk took the full-rebuild merge. Its exact-capacity
      vectors then also made the next live append reallocate. Now one insert per field per
      chunk (`apply_history_runs`, preceding included), merging only the overlap and
      splicing it in.
    - **Prepend and evict moved whole series.** `Series` columns are now a `Col` (Vec plus
      head offset): prepends use front room (amortised), eviction is a head advance. Test
      `column_prepends_appends_splices_and_drops_the_front`.
    - **Reads did a binary search per output under the cache lock.** `read_vector` now
      walks forward (8 linear steps, then a search).
    - Probe: the final verify retries while anything is bad (up to 90 s) and counts only
      the last attempt. A re-read of history evicted per §8 shows NaN, or a held value in a
      gap not yet refetched (§5.3). The analysis stops at the final verify.
    - 1 h heavy load on case1-veth, three runs: loaded in 5.7–8.3 s (7.5–10.9 Msamples/s),
      latency during the load p95 0.44–0.72 s (target < 0.5), after the load p95
      60–180 ms, 0 bad. Before: not filled after 600 s, latency 568 s.
    - Bench, same 272 fields over 1 h: (A) decode + thin 24.7 Msamples/s, (B) full
      single-thread history preparation 19.7. The limit is now the server's per-connection
      history thread (5.6 s CPU for the load).
    - **User decision: profile the server first, then decide** (options: parallel history
      preparation, or judging against (B)). `run.py server up --profile` runs an unstripped
      database `eu-stack` can sample.
  - Server profile, 1 h heavy load (`eu-stack`, unstripped server via `run.py server up
    --profile`):
    - **Half the connection thread's time was clock reads.** `Chunk::first_timestamp` used
      `unwrap_or(TimeStamp::now())`, which reads the clock on every call. This machine's
      clocksource is **HPET** (slow `clock_gettime`), and the call sits on the range reader's
      RAM-chunk lookups. Fixed with `unwrap_or_else`, plus the same pattern in
      `diskstore.rs` (new-file timestamp) and `database.rs`. Load rate 7.5–10.9 →
      15.2–17.3 Msamples/s.
    - The rest is spread out: pread, thinning, codec, zstd, some Vec growth. No single hot
      spot. During part of a load the server blocks in `send` because the client is
      reading/processing at ~20–30 MB/s.
  - More client fixes:
    - `read_vector` steps grid times exactly (`grid::Times`, quotient and remainder) instead
      of a u128 division per output. Test `times_iterator_matches_time`.
    - The session thread yields the cache lock (`MutexGuard::bump`) after each field of a
      history chunk, with its coverage added first.
    - Probe `check_filled` reads 16 points per window plus a binary search, not whole windows.
      It had stalled the probe's update for ~0.5 s each second on 1 h windows.
  - 1 h heavy load on case1-veth now (several runs):
    - loaded in 3.6–4.3 s, 14–17 Msamples/s: 57–70% of bench (A) 24.7, 72–88% of (B) 19.7;
    - live latency during the load p95 0.46–1.03 s (only ~20 frames, so p95 ≈ the worst
      stall); after the load p95 80–235 ms;
    - 0 bad.
    - Remaining stalls: live messages queue behind history chunks in the client's single
      session thread, which processes history at about the rate the server sends it.
  - Telemetry tests: 130 pass; telemetry_c 15 and ssdb-synth 3 pass.
  - **User decision: live-first client queue.** The reader thread puts history chunks (and
    errors for a request) on a bulk channel, and everything else on the live channel. The
    session thread handles all queued live input, notifies, then takes at most one history
    chunk.
    - A chunk's new metadata is sent ahead of it on the live channel (ids are per connection,
      and a later live batch may use one). Before taking a chunk, the session drains the live
      channel: `select!` picks at random, and taking a chunk before its metadata silently
      dropped that field's runs and left a gap that was never refetched (seen once, one field,
      ~44 min). Unknown metadata ids are now logged as errors.
    - Kst is notified after each round. Before, the session drained *everything* queued
      (history included) before notifying.
  - **Bug from the lock yield:** a reader calling `dirty_ranges` during the yield marked the
    chunk's batch serial as seen, so later fields of the same chunk were never reported. Kst
    would show a gap until Reload. Fixed: a new batch after each yield.
  - Probe: each vector keeps its own copy of the window (`Mirror`), as Kst does: appended,
    trimmed, patched from dirty ranges. Fill checks and verify check that copy. Re-reading the
    cache had refetched history evicted by design (§8) and hidden the missed dirty ranges.
  - 1 h heavy load on case1-veth, six runs: all filled, 0 bad; loaded in 3.9–4.5 s
    (13.8–16.1 Msamples/s); latency during the load p95 389–759 ms (4 of 6 < 500); after the
    load p95 74–232 ms.
  - **Direct matrix** (`~/ssdb-phase8-results/latency-direct-20261127-173535/summary.md`). Idle
    p95 meets target on all clean profiles: case1 221, case2 111, case3 182, case4 323,
    slow-clean 347 ms.
    - Bursty: nz-hotel idle p95 560 (370); starlink 304 (325); slow-bursty 573 (375).
    - Loads (1 h window on fast links; 600 s on case 4, nz and starlink; 60 s on the slow
      profiles; heavy session):
      - case1 cold/warm 5.7/4.4 s, p95 during 663/447 ms;
      - case2 6.2/4.8 s, p95 during 369/614 ms (68–73% of iperf3);
      - case3 11.8/17.8 s, p95 during 567/671 ms;
      - case4 55 s, 91% of iperf3 (94% steady), p95 during 650 ms (< 1 s ✓);
      - nz-hotel 116 s, 51%, p95 767;
      - starlink 91 s, 72%, p95 2.3 s (q max 4 s).
    - **slow-clean / slow-bursty went degraded**, with "wrong" values = degraded ZOH not yet
      refilled. Expected: the heavy session's live data (~0.27 Mbit/s) is about the whole
      0.28 Mbit/s link. **Asked the user** which session to use for the slow-link load
      judgement.
    - Bench figures in that run are unreliable. Cold (A) 23.5 then (B) 35.3 in the same
      process (B reads a warm cache); warm (A) 55.3 — not comparable with the earlier 24.7.
      To fix: run (A) and (B) separately, each cold (caches dropped) and warm (second run).
  - **Bug (client cache), found by case3 warm** (25M wrong values): history older than H is
    handed over and evicted (§8). The next, older chunk's affected range ran to the next
    cached sample, across the evicted range, so a re-read of its dirty range replaced the
    consumer's correct copy with the chunk's last value held. Kst would show this too. It only
    happens when the load is slower than eviction, hence case3, not case1. Fixed: a history
    chunk's affected range stops at the first uncovered time after its end. Test
    `history_dirty_range_stops_where_coverage_ends` (checked to fail without the fix).
    case3 re-run: 0 bad cold and warm; load 11.7/16.9 s (42–60% of iperf3 95 Mbit/s, which is
    noisy on this lossy profile: 40 earlier); p95 during the load 660/819 ms.
  - Telemetry tests: 131 pass. `client::tests::connects_reads_history_and_live_…` failed once
    in a full run and passed alone: watch for flakiness.
  - **User decision: light session for the slow-link history load.** The heavy session on
    slow links becomes a separate degraded-mode test (still to write). `run.py`:
    `load_session()`; light session with a 600 s window on the 0.3 Mbit/s profiles.
  - Bench methodology fixed: `SSDB_BENCH_PART=A|B`, each run cold (caches dropped) and then
    warm. Same 272 fields over 1 h: cold (A) 22.4, (B) 23.6; warm (A) 53.8, (B) 34.4
    Msamples/s. The lazy-clock fix helps the bench too. The client reaches 12–14 (26% of warm
    (A), 54% of cold): its single session thread is the limit, ~2.5× below the server's (B).
  - Run `latency-slowlight-181250`:
    - slow-clean (light): idle p95 369 (400 ✓); load 67 s, not degraded, 87% of iperf3
      (target 95), p95 during the load 1.28 s (start transient, q max 2.2 s); 0 bad.
    - slow-bursty (light): idle p95 6.2 s (bursty loss on 0.3 Mbit/s: multi-second live
      stalls, probably TCP RTOs; to look at); load 128 s, 49%; 0 bad.
    - case1: p95 during the load 307/557 ms cold/warm; 0 bad.
  - **User decision: finish the matrix first** (ssh, then the remaining step-5 scenarios), then
    prioritise: client throughput (parallel decode) vs slow-link tuning.
  - **`--via ssh` matrix** (`latency-ssh-20261127-182510`, `latency-ssh-slow-184632`). All 0 bad.
    - Clean profiles like direct:
      - idle p95: case1 190, case2 232, case3 162, case4 314, slow-clean 378 ms;
      - load: case1 4.7 s (p95 during 544/582), case2 5.5–5.6 s (563/681), case3 8.9–17.9 s
        (606/647), case4 56 s (807 ms, 90% of iperf3), slow-clean 67 s (1.25 s);
      - iperf3 through the tunnel: 1742 / 191 / 76 / 2.8 Mbit/s; it failed on the 0.3 Mbit/s
        profiles ("unable to receive results"; `run.py` now records that and continues).
    - Bursty: nz-hotel idle p95 675, load 114 s; slow-bursty idle 518, load 128 s.
    - **starlink via ssh: idle p95 25.7 s, during the load 116 s.** At 14 s nothing arrived
      for > 5 s, the client declared the link dead (as designed, §10.1), and reconnecting
      through the tunnel took ~25 s: every connection shares ssh's one TCP connection, which
      was in RTO backoff.
      - Likely cause in the test model: netem's Gilbert–Elliott bursts count packets, not
        time. On a thin stream (~10 packets/s) a "5-packet" burst also eats the
        retransmissions, and the RTO backoff passes 5 s. Real drops are time-based.
      - `TCP_THIN_LINEAR_TIMEOUTS` exists on this kernel (socket option and sysctl).
        Discussed with the user as a possible server-side mitigation (not inside ssh).
  - **User decisions after the full summary (2026-11-27):**
    - Latencies are well within usable; only load-time latency missed, and it is far better
      than other datasources (no updates at all during a load). **§12.3 load-latency target
      raised to p95 < 1 s on every case**, so cases 1–3 pass as measured. Latency fixes only
      if easy and they don't cost throughput.
    - **Focus: link use**, loading history as fast as possible.
    - Agreed steps:
      1. commit (after rebuilding the plugin and running its tests);
      2. time-based bursty loss model, and test `TCP_THIN_LINEAR_TIMEOUTS`;
      3. finish the step 5 scenarios;
      4. client throughput (parallel decode).
  - Kst plugin rebuilt against the new client: testdatavectorstreaming 9 and testssdbsource 5
    pass.
  - **Next (resume here):** step 2 (time-based bursts), then step 3, then step 4.

## Decisions (approved by the user, 2026-11-27)
All reflected in the spec and plan:
- Chunk floor 4 kB, not 8 kB (spec §7.4, §14).
- Overload drain ends when all queued history is receipted; the degrade decision uses the round
  trip of a tiny message sent after the drain, waiting at most 5 s (spec §7.6). The start-of-load
  seed waits for RTT_min, and W starts at W_START (spec §7.4).
- All fields of one history request share one decimation (spec §7.2).
- `localhost` is no longer mapped to 127.0.0.1. Settings keys are the address as typed, so
  `localhost:P` and `127.0.0.1:P` are separate entries (spec §11.1). Expected.
- Commits: cmd-tlm `5ba8883`, kst-plot `015c6f92`, both on `ssdb-server-claude`.

## Decisions for Phase 8 (approved by the user, 2026-11-27)
- Phase 8 plan approved (detailed list in the plan's Phase 8 section).
- Network profiles: case 3 = `uoft-princeton`, case 4 = `nz-hotel`, plus `mcmurdo-starlink` and
  `slow-bursty`. Numbers are notional, and bursty drops matter most. Recorded in spec §12.1.
- §12.3 is pass/fail on the **clean variants**. The bursty profiles are judged on behaviour, and
  their figures are reported.
- The "link rate" in the fill target is single-stream iperf3 TCP throughput on the same profile,
  not the configured netem rate.
- Privileged steps: the `ssdb-netem` wrapper, with a NOPASSWD sudoers rule (user option A).
  openssh-server, autossh and iperf3 are installed (no iperf3 daemon).
- Stores live in `~/ssdb-phase8-store`, locally and on bee. Long runs are fine; tell the user when
  they start and stop. The 24 h soak runs on bee.
- For reference: the user measured home office → UofT at 17 ms and 950 Mbit/s. The TCP connect
  time from this machine to bee was 27 ms.

## Reminder for the user's separate packaging/version session (not Phase 9)
- The kst deb's `Provides: kst-datasource-abi-N` must become **4**: `KST_DATASOURCE_IID` is now
  `com.kst.DataSourcePluginInterface/4`. cmd-tlm/packaging/kst-ssdb/build.sh derives the kst-ssdb
  dependency from the IID, so the two must agree.
- kst-ssdb build: the Rust library now pulls in zstd-sys, which bundles its C source (a C compiler
  suffices); Qt6 DBus is optional (logind resume hook).
- Version numbers are not updated anywhere yet.

## Handoff for Phase 8 (what a fresh session needs beyond the spec and plan)

### Code map
- Rust (ss/cmd-tlm, `telemetry/src/`):
  - `subscriber/{grid,codec,stream_compress,thin,decimate,proto,tunables,reference}.rs`;
  - `subscriber/server/{mod,flow,live,history,tests}.rs`;
  - `subscriber/client/{mod,cache,conn,intervals,tests}.rs`;
  - `diskstore/{live,range}.rs` (live tail, range reader);
  - `database.rs` (accept loop, `handle_client`, database id);
  - C API: `telemetry_c/src/subscriber.rs` → `telemetry_c/c/flightapi.h`.
- Kst:
  - `src/datasources/ssdb/ssdbsource.{h,cpp}`;
  - `src/libkst/{datasource.h,datavector.*,datamatrix.*}`;
  - tests in `tests/core/`.
- Every tunable is in `subscriber/tunables.rs`; the post-drain wait is `DRAIN_DECISION_WAIT` in
  `server/flow.rs`. Tests can override server constants with `ServerConfig`/`FlowConfig`, but
  the database binary always uses the defaults: there are **no CLI flags or env vars for the
  tunables yet**. Phase 8 tuning needs a way to set them, e.g. env vars read by
  `ServerConfig::default()` and the client. Adding that is a small code change.

### Building and running
- Rust: `cd ss/cmd-tlm && cargo test -p telemetry -p telemetry_c` (~15 s; run
  `cargo test --workspace --no-fail-fast` for everything). The 10 `commands_lib` failures are
  pre-existing.
- Binaries: `cargo build --release -p database -p ssdb-synth -p telemetry_c` →
  `target/release/{database,ssdb-synth}`. Careful: passing `--example` restricts cargo to the
  examples, so binaries are not rebuilt.
- Server: `database -R <root> --read-from-disk --port <P>`. Without `--read-from-disk` only
  about 60 s of history is readable.
- Kst:
  - `cd kst-plot/build && cmake -DKST_BUILD_TESTS=ON .. && cmake --build .` (Kst rebuilds
    `libtelemetry_c.a` via cargo);
  - run tests with `QT_QPA_PLATFORM=offscreen ./bin/testdatavectorstreaming` and
    `./bin/testssdbsource`, which needs the release `database` and `ssdb-synth`;
  - run Kst with `./bin/kst` and open `ssdb://localhost:<P>`.
- Flow-control simulation: `cargo test -p telemetry --lib explore_floor -- --ignored --nocapture`
  (link model in `server/flow.rs` tests). Useful before netem runs.

### ssdb-synth (deterministic, for exact checks)
- **Options:** `-t host:port`, `--slow N` (5 Hz f64), `--medium N` (500 Hz u16, gain 0.01),
  `--fast N` (1 kHz f32), `--matrices N` (5 Hz 8×8 u16), `--backfill SECS`, `--duration SECS`
  (0 = forever), `--tick-ms`, `--lag-fraction F --lag-ms MS`, `--jitter NS`. The default is the
  heavy mix (1370/24/6/2 = 1402 fields).
- **Values:**
  - sample i of a field at rate r is at i·10⁹/r ns (+ deterministic jitter if set);
  - slow = i; med raw = i mod 65536; fast = i mod 100000; img elements = i mod 1000;
  - so at 5 Hz frames, a slow field's value at frame f is exactly f.
- **Not done yet:** irregular-timestamp *bursts* (jitter only shifts samples) and "deterministic
  seeds" beyond the fixed hash. Add if a test needs them.

### Environment facts (this machine)
- `tc` and `ip` exist, but `sudo` needs a password: the agent **cannot run netem/namespace
  commands itself**. Write the scripts so the user runs them with sudo, or ask the user to set up
  sudo/namespaces first.
- `sshd` and `autossh` are not installed, so the `ssh -L` profiles need them or the university
  server. `perf` is disabled (perf_event_paranoid = 4).
- The session scratchpad is tmpfs (RAM): fine for stores up to a few GB, but it gives warm-cache
  numbers only.
- University server (spec §12.6): soak, case-3 endpoint, manual remote test. Access details are
  not recorded anywhere; ask the user.

### Not yet exercised (Phase 8 should cover)
- Degraded live mode end to end (marking and client refill); only the state machine and the
  client `degrade()` are unit-tested.
- The consumer send timeout (stalled reader with full socket buffers); dead-client drop is tested
  (≈10 s).
- `network_changed` / sleep-resume hooks; the cache budget binding H; eviction plus re-fetch in a
  real Kst session.
- Live-latency, link-fill and GUI-cost **instrumentation does not exist yet**. The link scalars
  (`QUEUE_DELAY`, `LINK_RATE`, `THROUGHPUT`, `RTT`) are available in Kst. Measuring "frame
  available → shown" needs a probe: e.g. a test client that timestamps the frame-count advance
  against the server's write time, both on one host.
- The slow-link start-of-load transient (≈7 s at 0.3 Mbit/s, spec §7.4).
- Several Kst sessions per client and several databases per server; the manual remote kit
  (no Kst session-file template exists yet; create one with a label showing the link scalars).

### Pitfalls met so far
- `pkill -f <pattern>` can match the invoking shell's own command line: use PID files.
- Contributor writes are asynchronous: before history checks, wait until the field's latest
  stored sample is the last one written (see `wait_for_latest` in `server/tests.rs`).
- Snapshots publish at most every 200 ms; history reads merge the live tail to cover this.
- A field that stops writing never has its final decimated block pushed live (§5.4); tests must
  skip it.
- Headless Kst: after `UpdateManager::doUpdates`, call `viewItemUpdateFinished()`, or later
  updates are deferred forever.
- New-session kst-plot untracked files that are not part of this work: `.github/`, `.vscode/`,
  `countLines.py`, `devel-docs/*` (2 files), `sample_data/gyrodata.dat`, `ssdb_old/`.
