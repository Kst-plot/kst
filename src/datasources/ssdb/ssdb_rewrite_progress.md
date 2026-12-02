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
| 8 | Test harness and acceptance | steps 1–9 and order items 1–2 done (2026-11-30); one-sample shift and disk-sync fixes done; 8 h bee soak on disk PASS (2026-12-02); then probe A's RSS steps, McMurdo debs, 24 h soak |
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
  - Committed (step 1): cmd-tlm `213ed14`, kst-plot `c8c8357d`.
  - **Step 2, time-based bursty loss:** `profiles.py` `bursts` and `run.py` `Bursts`, the default
    for bursty profiles (`--loss-model ge` keeps netem's packet-counted model as a stress
    case).
    - Base loss 0.1% independent, plus scripted total-loss bursts:
      - nz-hotel and slow-bursty: 0.2–2 s, exponential gaps averaging 55 s (~2%);
      - starlink: 0.2–0.4 s every 13–17 s, with a ±20% delay step.
    - Results, direct / ssh, all 0 bad, no disconnects:
      - nz-hotel: idle p95 341/331 ms; 600 s load in 56/57 s (2.6 Mbit/s, about iperf3);
        p95 during the load 663/727;
      - starlink: idle 317/315 ms (GE model via ssh had 25.7 s); load 33 s (4.3 Mbit/s);
        p95 during the load 757/912;
      - slow-bursty (light): idle 335 ms / 1.0 s; load 75 s; p95 during the load 2.5/2.7 s.
    - The 25 s ssh stalls were the packet-counted loss model on a thin stream.
  - `TCP_THIN_LINEAR_TIMEOUTS`: server tunable `SSDB_TUNE_THIN_LINEAR_TIMEOUTS` (default off)
    sets it on subscriber sockets (socket2 `all` feature); `run.py server up --tune N=V`;
    `ssdb-test/thin_test.sh`. GE starlink, 5 min idle each: off had 1 disconnect, 27 frames
    late > 2 s, max 5.9 s; on had 1 disconnect, 41, max 10.1 s. **No benefit seen: leave off.**
  - **ssdb-synth reconnects** when the database goes away and resends its unsent samples
    (needed for the fault rows).
    - Finding: stopping the database, by `kill -9` or gracefully (SIGINT), loses the last
      frame of writes in flight (~170 samples). The contributor protocol has no
      application-level acknowledgement. This is a property of the existing database; fault
      tests must exclude that frame.
  - Step 3 scenarios: `ssdb-test/scenarios.py`, `run.py scenario NAME…` (liveshare, steps,
    longload, degraded, outages; per-phase analysis).
  - Scenarios run 1 (`scenarios-20261127-195138`; analysis later improved: fill counts only
    while history loads, plus time to live again after a change):
    - liveshare (case 4 at 0.6 Mbit/s, live ~half): 91% of the netem rate while loading,
      p95 623 ms, 0 bad.
    - outages (case 3, light): 3 s gives no disconnect, live again 0.6 s after restore;
      10/30/60 s disconnect as designed, live again after 1.3/0.4/3.6 s; gap fill exact
      (0 bad).
    - steps (case 4, 1 h load): no false degraded mode, no disconnect; 82–93% of the netem
      rate per phase (85–95% of iperf3). The run was too short for the load (now 330 s).
    - **degraded: never recovered** after the link opened to 3 Mbit/s (150 s, 90 pending,
      degraded ZOH values never refilled).
      - Cause: `queue_delay` counted the age of the oldest *unreceipted* tiny message from
        RTT_min, but the client legitimately holds receipts for up to one receipt interval
        (update period ÷ 2). So healthy messages looked queued by ~100 ms+, and single
        samples ≥ LIVE_LIMIT ÷ 4 kept resetting recovery.
      - Fixed: `Flow::set_receipt_hold` (set from the client's update period) is subtracted
        from that term. Spec §7.4 defines q from measured RTTs only. Test
        `receipt_hold_is_not_queueing`.
      - Recovery also doubled RECOVER_TIME once (re-entry within 2× of the last recovery).
        Spec has no cap on doubling: possible question for the user.
  - **Link fill on case4-clean / nz-hotel** (light mix on tmpfs, 1 h window, ~21 MB per load;
    `ssdb-test/qallow_test.sh`, `fill_test.sh`):
    - steady state is close to full; the per-load overhead is the ramp (first 5 s at 0.9–1.8
      Mbit/s) plus mid-load dips;
    - Q_ALLOW 300 / 500 / 800 ms: case4 whole-load 93/95/97% of iperf3; load time 67.6/63.8/
      62.1 s; p95 during the load 714/1082/1507 ms;
    - experimental R_h peak-hold (`SSDB_TUNE_RH_HOLD_MS`, default 0 = off) over 2 s or 4 s:
      **no benefit** (65–66 s either way). Q_ALLOW 500 with hold 2 s: 62.5 s, 2.74 Mbit/s,
      p95 1.12 s.
    - **To ask the user:** Q_ALLOW 300 → 500 ms (~4% faster loads on 3 Mbit/s links,
      +~0.4 s load latency, just over the 1 s target), or keep it.
  - User (2026-11-27): start the 40 min longload when ready; away for a while.
  - Running: heavy server restart, then scenarios degraded and steps, then longload
    (`scenarios2-*`).
  - **Scenarios run 2** (heavy server on disk, `~/ssdb-phase8-results/scenarios2-20261127-204942*`):
    - degraded (slow-clean, then 3 Mbit/s at 90 s): enters degraded at 13 s, leaves at 25 s
      (recover), re-enters at 64 s, leaves at 96 s (6 s after the link opened). The held refills
      drain (pending 150 → 0 by 104 s). Final verify 0 bad. The receipt-hold fix works.
    - longload (case 4 at 0.7 Mbit/s, heavy, 1 h window, 40 min): filled at 1762 s, 92% of the
      netem rate the whole way, latency p95 616 ms, max 1.35 s, q max 1.1 s, no degraded mode, no
      disconnects; 0 mismatches over the run and 0 bad at the end.
    - steps: per phase 79–94% of the netem rate, p95 665–910 ms, no false degraded mode, recovery
      ≤ 1 s. The load does not finish in 330 s (about 140 MB at ~2.6 Mbit/s); it finishes during
      the final-verify retries.
    - **Open bug (intermittent):** in this steps run, 11900 samples stayed wrong (not NaN) through
      the 90 s of retries: one frame at each of 4 times (~50, 37, 27 and 27 min old), in all
      fields of a kind. Wrong value, e.g. 218.34 for 606.48. The bad frame moved back one frame
      per probe update: each update fixed frame F and broke F−1. The stored data is right: a
      fresh 2 h probe over the same span had 0 bad. So the fault is in the client cache, or in
      the probe's mirror or dirty ranges. The probe now logs, in the final check, the dirty
      ranges handed over (`dirty` events, for vectors `*_0000`), and a fresh re-read of the
      first bad range per vector (`fresh` in the verify event): this tells a stale mirror from
      wrong cache content. A rerun with these diagnostics (`steps-diag-215953`) was clean, and
      the bug showed again in `steps-diag1-220604` (99 samples of med_0004).
    - **Cause:** the cache was right (the fresh read matched); the mirror held 186.99, the
      preceding value held, and no dirty range covered the frame. A history chunk's dirty range
      started at its `preceding` sample, before t0, even when (preceding, t0] was not covered
      (handed over and evicted: the heavy 1 h window is larger than the cache keeps, §8). The
      consumer re-read those outputs as the held value. That read asked for a refetch, and the
      refetch chunk's preceding sample was one frame earlier again, so the wrong frame walked
      back one frame per update. This is the mirror image of the end clip fixed earlier.
    - **Fix (cache.rs `apply_runs_inner`):** if anything in (a, t0] is uncovered, the affected
      range starts at t0+1. Within a frame the walk now stops at once: the refetch from a
      frame's start time gives a chunk whose range starts at that frame boundary.
      `apply_history_runs` takes the chunk start. Test
      `history_dirty_range_starts_where_coverage_starts` fails without the fix and passes with
      it; telemetry: 133 tests pass. Three steps runs with the fix (`steps-fix{1,2,3}-*`): 0 bad
      in each (the final check retried 28–36 s while the load finished); per phase 81–95% of
      the netem rate (66% in one run's first 40 s), p95 643–882 ms, no degraded mode.
  - **Q_ALLOW raised to 500 ms** (user decision, 2026-11-27): tunables.rs and spec §3, §7.4, §14.
    Measured on case 4: load-latency p95 1.08–1.17 s, just above the §12.3 1 s target.
  - **RECOVER_TIME cap and decay** (user decision, 2026-11-27: "2 min cap plus decay, and
    measure it"). `RECOVER_TIME_MAX` = 120 s (tunable `RECOVER_TIME_MAX_MS`). Decay rule, my
    choice: each 2 × RECOVER_TIME spent out of degraded mode, counted from the last recovery or
    the last halving, halves it again, down to its initial 10 s. That is the same span the
    "recurs shortly after" test uses. Spec §7.6 and §14 updated. Test
    `recover_time_doubles_up_to_the_cap_and_decays_when_stable`.
  - **Measured: degraded mode can get stuck** (scenario `flap`: slow-clean 0.3 Mbit/s for 300 s,
    0.2 for 180 s, 0.3 for 180 s, then 3 Mbit/s; and `degraded`; run `flap-230501`, server
    trace in `~/ssdb-phase8-results/db-*.log`):
    - flap: degraded at 04:05:58, out at 04:06:21; in again 12 s later, so RECOVER_TIME doubled
      to 20 s; out after 160 s; in again 9 s later (40 s); then **never left**, including
      3 min on the open 3 Mbit/s link. degraded: the same, stuck after the link opened.
    - Cause: on the 300 ms path, a single TCP retransmission (0.1% loss) makes one tiny
      message's RTT about 0.64 s, so q ≈ 0.34 s, above LIVE_LIMIT ÷ 4 = 250 ms. That happens
      every ~15–25 s even on the open link (trace: rtt 0.64 among 0.30). The spec's rule
      needs **every** sample below 250 ms for RECOVER_TIME: at 10 s that usually succeeds; at
      40 s almost never; at the 2 min cap, practically never. The doubling (with or without a
      cap) makes recovery impossible on long lossy paths. Yesterday's degraded run recovered
      because its relapse came 38 s after recovery, so it never doubled; tonight's came after
      12 s, probably because Q_ALLOW 500 queues more history after a recovery.
    - The decay doesn't help here: it only acts out of degraded mode.
    - **Experiment, default off:** tunable `RECOVER_PCT` (default 100 = the spec's rule): leave
      degraded mode when q < LIVE_LIMIT ÷ 4 for at least that percentage of the last
      RECOVER_TIME, after at least RECOVER_TIME degraded. Test
      `recover_pct_lets_isolated_spikes_through`. Measured (`flap-pct90-232844`,
      `flap-pct100-232844`, each with the server trace `db.log`):
      - 100 (the spec's rule): flap stuck again in its third episode (never left, 843k samples
        not refilled at the end): reproduced. Its degraded scenario recovered, 35 s after the
        link opened (RECOVER_TIME 20 s).
      - 90: never stuck; 0 bad in both. RECOVER_TIME went 10 → 20 → 40 → 80 → 120 → 120 s (the
        cap holds), with 1–12 s of each window over the threshold. Out of degraded mode 8 s
        (flap) and 20 s (degraded) after the link opened. The cap's cost shows on the 0.2 Mbit/s
        phase: retries at full rate every ~2 min, live p95 6.8 s in that phase. **Question for the user:** adopt a tolerant recovery test, i.e. a change
      to the §7.6 rule, or another remedy (a threshold relative to RTT_min, or ignoring single
      round trips)?
  - **Step 4, profile first** (`ssdb-test/client_profile.py`: eu-stack samples of the probe and
    the `--profile` database during heavy 1 h loads on case1-veth; results in
    `~/ssdb-phase8-results/client-prof-*`, `client-prof-db-*`):
    - client session thread: idle 33–36% (parked in select, waiting for input); busy in cache
      inserts ~48% (`apply_runs_inner`: memcpy 20%, Vec extend/resize ~30% of samples
      inclusive), lock waits against the reader (Kst's update) 8–10%, zstd decompress 2.6%,
      codec decode 4–6%. **A decode worker would gain < 10%: not done.**
    - server connection thread: `HistReq::prepare` 65% (read_range 32%, zstd 8%, encode 5%),
      idle 26%.
    - Over each load: in the first half the server is ~100% busy and the client idle 25–60%;
      in the second half the client is ~100% busy and the server idles (inserts cost more as
      the cache grows). Each side limits one phase; speeding up either gains at most
      ~1.3–1.5× on a load that takes ~4 s on a fast link.
    - The bigger link-use gap is case 3 (100 Mbit/s, 20 ms): 40–57 Mbit/s of 95, at only 4–5
      Msamples/s, far below either CPU limit, yet q reached 0.47–0.67 s, more than the netem
      queue holds (~0.12 s). So flow control is reacting to queueing elsewhere (socket
      buffers, or client receipt delay). Being traced now (`c3trace-*`).
  - **Case 3 trace** (`c3trace-002435`, server flow trace in `db.log`): iperf3 64 Mbit/s this
    run; load cold 50.1 Mbit/s (78%), warm 31.7. Cold: R_h reached 90–100 Mbit/s 3 s in, with
    q ≈ 0.4 s; then a loss episode (rtt 0.9 s) and 25–45 Mbit/s for the rest, q 0.3–0.7 s, and
    unacked ≈ W. The netem queue holds ~0.12 s, so the rest of q is in the server's TCP send
    buffer: TCP's congestion window (cubic under 0.1% random loss) sets the rate, and our
    window only keeps ~Q_ALLOW of data buffered for it. That is the same limit that makes
    single-stream iperf3 vary 40–95 Mbit/s on this profile. Warm loads were slower than cold
    in every case 3 run; a candidate cause is Linux caching a low ssthresh per destination
    (tcp_metrics) after a lossy connection. Testing that needs root (`ip tcp_metrics
    flush`).
    - Possible lever, **needs the user** (a root system change and a design choice): BBR on
      the server's socket (`TCP_CONGESTION`), which tolerates random loss. `tcp_bbr.ko` exists
      but is neither loaded nor in `tcp_allowed_congestion_control` (reno cubic).
    - Is our window the limit? Case 3, three runs (cold + warm) each (`qa500-c3-*`,
      `qa2000-c3-*`):
      - Q_ALLOW 500: 53, 66, 37, 49, 38, 54 Mbit/s (mean 49.5), load 10.2–18.1 s (mean 14.1),
        p95 0.47–0.96 s.
      - Q_ALLOW 2000: 37, 35, 47, 87, 57, 89 (mean 58.6), load 7.5–18.9 s (mean 13.1),
        p95 0.47–1.37 s.
      - iperf3 in the same runs: 36–70 Mbit/s.
      - The difference is within the run-to-run spread, so our window isn't the limit on
        case 3: TCP (cubic under random loss) is. A single 10 s iperf3 run is a noisy
        reference here: six of the twelve loads beat that run's iperf3. Warm slower than
        cold did not reproduce (warm faster in 5 of 6).
  - Stopped a leftover test database of mine (port 47311, scratchpad store, from 2026-11-27
    14:06).
  - **State at the end of the night (2026-11-28 ~01:45):** heavy server restarted at default
    tunables (1 h backfill), netem cleared. Nothing committed since `c8c8357d`. Telemetry: 135
    tests pass. Uncommitted:
    - the dirty-range start clip and its test;
    - the probe diagnostics;
    - Q_ALLOW 500;
    - RECOVER_TIME_MAX and the decay, with their tests;
    - the RECOVER_PCT experiment (default off), with its test;
    - the flap scenario and degraded metrics;
    - `client_profile.py`;
    - spec §3, §7.4, §7.6 and §14.
  - **Questions for the user:**
    1. Recovery rule (§7.6): adopt a tolerant test, e.g. RECOVER_PCT 90? With the spec's
       rule, doubling makes recovery impossible on long lossy paths (stuck in 2 of 2 flap
       runs, and in a degraded run).
    2. Case 3 link use is TCP-limited. Try BBR on the server socket? It needs root (load
       `tcp_bbr`, add it to `tcp_allowed_congestion_control`) and is a design choice.
    3. §12.3 load-latency target with Q_ALLOW 500: case 4 p95 is 1.08–1.17 s, against 1 s.
  - **Step 4 outcome so far:** the profile shows no single client bottleneck, so the decode
    worker was not built. Options if more fast-link speed is wanted: server-side parallel
    history preparation (first half of a load), and cheaper cache inserts (second half).
  - **Next (resume here):** the user's answers to the three questions; then the remaining
    Phase 8 steps 6–11.

- **2026-11-28, user decisions after reviewing degraded mode:**
  - The question is when and how to speed up, and that can only be learned by trying. On lossy
    links q is too noisy to tell when to leave degraded mode, and thinned data says nothing
    about whether full-rate data fits. A flaky automatic system is worse than a robust manual
    one, so **automatic degraded mode is removed**. For an overfull link the datasource does
    nothing out of the ordinary except warn.
  - **History gate:** no history while q > LIVE_LIMIT (stateless). **Warning:** set when q has
    stayed above LIVE_LIMIT for LIVE_LIMIT_HOLD (3 s), cleared after the same time at or below
    it. My choice: the symmetric hold for clearing (it stops the warning flickering). Tell the
    user.
  - Thinning stays the user's remedy: "read 1 sample per N frames" in the data range dialog
    already does it. A toggle key or button is a possible future Kst feature, not part of the
    datasource.
  - §12.3 load-latency target raised to **1.2 s** with Q_ALLOW kept at 500 ms (noted for future
    tuning). Fast-link throughput at ~50% of the server read rate **accepted** (noted for future
    work). BBR: leave it. All three noted in spec §14 "Noted for future work".
  - Checked before deciding: with nothing thinning, a link too slow for live data is safe
    today. Writes block, TCP holds the queue, the live cursor falls back to storage reads, and
    memory doesn't grow; `SEND_STALL_TIMEOUT` still drops a socket that accepts nothing.
- **Degraded mode removed** (cmd-tlm, uncommitted):
  - flow.rs: Draining/Degraded/RECOVER_* replaced by `q_over` (the gate) and `Overload { warning,
    since }`. Tests `overload_gates_history_at_once_and_warns_after_the_hold` and
    `a_short_spike_gates_history_but_does_not_warn` replace the four old ones.
  - Protocol (still version 1, unreleased): `LinkStats.degraded` → `overloaded`;
    `LiveBatch.degraded` and `FrameRange` removed. Server: spf = 1 thinning, the degraded matrix
    rate and the per-batch frame range removed. Client: `Cache::degrade`, the history-request
    hold and the frame grid removed; `Status.overloaded`, with STATUS text naming the remedy, and
    the client logs each change. C API: `ssdb_status.degraded` → `overloaded` (same layout; Kst
    doesn't read it).
  - Tunables: RECOVER_TIME, RECOVER_TIME_MAX, DRAIN_DECISION_WAIT and RECOVER_PCT removed.
  - Spec §1, §5.7, §6, §7.2, §7.4, §7.5, §7.6 (rewritten), §10.2, §12.1, §12.3, §12.4, §13 and §14
    updated, plus README, summary and plan.
  - Harness: probe `over` flag (was `deg`); scenario `overload` replaces `degraded` and `flap`,
    and records server RSS per phase; run.py's load-latency threshold is 1.2 s.
  - Tests: telemetry 133 pass, telemetry_c 15, ssdb-synth 3.
  - `client::tests::connects_reads_history_and_live_and_reports_dirty_ranges` is flaky: 2 of 15
    runs fail alone, the same before and after the change (checked on `213ed14` in a detached
    worktree). In a failing run no batch arrived after the new sample (s0 = s1) though its frame
    was exposed. **Resolved (user approved the check): a testing error, not a code error.**
    With diagnostics over 20 runs, all 5 failures had the new sample in the same frame as the last
    history sample and after that frame's last output point, so nothing already shown changed
    and no dirty range was the right answer; all 15 passes had it in the next frame. The test now
    waits until wall time passes the next frame boundary before writing the sample: 30 of 30
    pass. The diagnostic line stays in the failure message (`SSDB_TEST_DIAG=1` prints it always).
- **Overload scenario, first run** (`overload-104422`, heavy session, 0.3 Mbit/s for 150 s, then
  3 Mbit/s): 0 bad of 982k checked, no disconnects, server RSS flat at ~340 MB. But at 0.3 Mbit/s
  the heavy session's live data fits (93% of the link): the warning came only from the
  start-of-load queue (q max 3.5 s), on after 9 s and off at 65 s, before the link opened.
  Moved the scenario to 0.2 Mbit/s for 180 s.
- **Fault rows** (`ssdb-test/faults.py`, 19 rows, one probe each, final exact verify):
  - First run (`faults-20261128-105217`) **invalid after `drop30`**. The 30 s iptables DROP also
    matches the synth's loopback connection to the database (the rule is per port in the
    netns), so one synth write blocked 47.7 s. The next write carried the whole backlog as one
    34.5 MB contributor message, which the database refuses ("Invalid size: 34551842"). The
    synth then resent the same refused batch after every reconnect (8807 times), so nothing was
    stored after 15:52:49. Every later row ran against a frozen database (frame count stuck,
    the same 13 missing samples at the end of the data).
  - **Finding for the user:** a contributor that stalls ~45 s on the heavy mix and then sends its
    backlog as one message is refused by the existing database, and doesn't recover. That's the
    contributor protocol's message-size limit (also behind the 2026-11-27 backfill failure).
  - Fixed in ssdb-synth: the live loop catches up in steps of at most 1 s of data.
  - Harness fixes: probe `--log-attempts` (the client's connection module at debug level;
    `RUST_LOG` module filters aren't parsed by simple_logger) and `--every-ms 20` for fault
    probes; reconnects also counted from the database logs (one port per connection); a row
    that restores something passes only if live data flows again afterwards.
  - Probe: `exclude A_NS B_NS` leaves writes lost at a database stop out of the checks.
  - Smoke rows before the synth failure: drop3 pass (no disconnect; the warning came on briefly
    during the blip: the queue built during the blip kept q > 1 s for ~3 s), handshake-stall
    pass (probe connected in 0.15 s with 5 stalled handshakes open).
  - Reruns (`faults-20261128-122523`, `faults3-20261128-125937`, `faults5-*`, `meanfix-1..5`;
    each row from its first valid run). More harness fixes on the way: the probe's log goes to
    stdout (simple_logger), so the harness was discarding it; the database logs of a
    restarted database are read too; spells before the first connection don't count; server
    connections are counted per probe start; lost spans are kept in `losses.json` with the
    server, so later runs against the same store leave them out. Each database stop lost 0.2–0.8 s
    of synth writes in flight (the contributor protocol has no acknowledgement); those spans
    are the only ones excluded.
  - **All 19 rows pass** (§10.2, §12.4):

    | row | disconnects | reconnected / live after restore s | attempts (gaps s) | STATUS seen | verify bad / checked (excluded) | other | run |
    |---|---|---|---|---|---|---|---|
    | drop3 | 0 | None / 1.11 | 0 () |  | 0 / 602925 (0) | {} | faults-20261128-122523 |
    | drop30 | 1 | 0.3 / 26.14 | 0 () | handshake timeout; link dead: nothing received for 5 s | 0 / 602860 (0) | {} | faults-20261128-122523 |
    | link-down | 1 | 0.43 / 0.61 | 2 (5.41) | handshake timeout; network changed | 0 / 602989 (0) | {"disconnected_after_s": 0.05} | meanfix-1..5 (cut 1.91 s into a mean block) |
    | path-move | 2 | 0.01 / 0.01 | 0 () |  | 0 / 602916 (0) | {} | faults3-20261128-125937/rows |
    | sleep | 1 | 0.2 / 0.2 | 0 () |  | 0 / 602993 (0) | {"server_dropped_after_s": 9.9} | faults3-20261128-125937/rows |
    | sleep-noevent | 1 | 0.4 / 0.4 | 0 () | connection closed: Serialization error: Hit the end of buffer, expected more data | 0 / 602960 (0) | {"server_dropped_after_s": 9.9} | faults-20261128-122523 |
    | db-kill9 | 1 | 3.37 / 3.34 | 0 () | connection closed: Serialization error: Hit the end of buffer, expected more data; connection refused: tunnel down? | 0 / 596727 (6102) | {} | faults-20261128-122523 |
    | db-term | 1 | 2.7 / 2.66 | 3 (1.11, 2.05) | connection closed: Serialization error: Hit the end of buffer, expected more data; connection refused: tunnel down? | 0 / 596726 (6102) | {} | faults3-20261128-125937/rows |
    | session-while-down | 1 | 0.96 / 1.13 | 5 (0.53, 1.06, 1.83, 3.23) | connection refused: tunnel down? | 0 / 590810 (12203) | {} | faults3-20261128-125937/rows |
    | bandwidth-drop | 0 | None / 0.1 | 0 () |  | 0 / 9836534 (103944) | {"overload warning": "yes"} | faults3-20261128-125937/rows |
    | handshake-stall | 0 | None / None | 0 () |  | 0 / 602872 (0) | {"connect_s": 0.05} | faults-20261128-122523 |
    | quiet-cut | 1 | 0.47 / 0.45 | 2 (5.98) | handshake timeout; link dead: nothing received for 5 s | 0 / 590534 (12203) | {"server_dropped_after_s": 10.0} | faults3-20261128-125937/rows |
    | slow-chunk | 0 | None / 0.09 | 0 () |  | 0 / 9871204 (69204) | {} | faults5-131523 |
    | stall-window | 0 | 0.0 / 0.2 | 0 () |  | 0 / 9837268 (103944) | {"W_at_stop": 261163, "unacked_hist_max_during": 260488, "overload warning": "yes"} | faults3-20261128-125937/rows |
    | ssh-kill | 1 | 1.15 / 1.13 | 6 (1.15, 1.86, 3.96, 3.97, 4.49) | connection closed: Serialization error: Hit the end of buffer, expected more data; connection refused: tunnel down? | 0 / 590722 (12203) | {} | faults3-20261128-125937/rows |
    | ssh-db-down | 1 | 4.68 / 4.65 | 6 (1.2, 2.15, 3.45, 5.72, 5.86) | closed during handshake: database unreachable behind tunnel?; connection closed: Serialization error: Hit the end of buf | 0 / 590505 (12203) | {} | faults3-20261128-125937/rows |
    | ssh-silent | 1 | 3.66 / 3.62 | 4 (6.14, 7.17, 5.97) | closed during handshake: database unreachable behind tunnel?; handshake timeout; link dead: nothing received for 5 s | 0 / 596803 (6102) | {} | faults3-20261128-125937/rows |
    | old-server | 1 | None / None | 7 (1.0, 2.0, 2.5, 5.5, 4.5, 6.0) | protocol unsupported (old server?) | 0 / 0 (0) | {} | faults3-20261128-125937/rows |
    | different-db | 2 | 0.27 / 0.24 | 0 () | connection closed: Serialization error: Hit the end of buffer, expected more data | 0 / 574538 (28267) | {"resets": 2} | faults-20261128-122523 |

    - `drop30`: reconnected 0.3 s after the drop ended; "live again" took 26 s because the same
      iptables rule also stalled the synth (its 47 s backlog then caught up in 1 s pieces).
    - The server dropped stale clients 9.9–10.0 s after they went quiet (sleep, quiet-cut).
    - Database restarts: reconnected 2.7–3.4 s after it listened again (backoff up to 5 s ± 25%).
    - stall-window: unreceipted history stayed at 260.5 kB against W = 261.2 kB while the client
      was stopped 8 s.
    - ssh rows: backoff grows (gaps 1.2 → ~6 s); STATUS showed "connection refused", "database
      unreachable behind tunnel?" and "handshake timeout" as the cause.
    - old server: "protocol unsupported (old server?)", attempts backing off to ~5–6 s, no crash.
    - different-db: automatic reset both ways, STATUS reason "connected to a different database".
  - **Client bug found and fixed (mine, from the 2026-11-27 night):** after a link cut just
    before a mean block completed, Kst would keep that block's provisional (partial) mean until
    Reload. The gap fill delivers the complete mean as a history chunk's preceding value, but the
    dirty-range start clip added for the `steps` bug dropped it (a partial block never counts as
    covered). Fix: no start clip for mean series (their preceding value is the block's own
    complete mean; a re-read gives the exact value, not a held one). Test
    `complete_preceding_mean_reports_its_block_dirty` (fails without the fix). Reproduced 5 of 5
    with the cut 1.91 s into a 2 s block before the fix, 0 of 5 after. Telemetry: 134 pass.
  - **Overload scenario at 0.2 Mbit/s** (`overload2-20261128-122523`): warning on after 12.6 s
    and on for the rest of the phase (93%), live data up to 17 s behind (q max 17.1 s); after the
    link opened, live again after 4.6 s and the warning off after 8.5 s; no disconnects; server
    RSS flat at ~107 MB; 0 bad of 984k checked.
  - **STATUS wording (user approved):** "connection refused: tunnel down?" became "connection
    refused (database not running, or tunnel down?)"; a database closing the connection shows
    "connection closed by the database" (or "… (reset)") instead of the decoder's "Serialization
    error: Hit the end of buffer". Test `a_database_closing_the_connection_reads_plainly`. Spec
    §10.1 and README updated.
  - Tests: telemetry 135, telemetry_c 15, ssdb-synth 3. Kst rebuilt: testdatavectorstreaming 9
    and testssdbsource 5 pass.
  - `testssdbmatrix` and `testwizardssdb` crash, but they are stale binaries from 2026-11-14
    (before the rewrite) and the whole `tests/regressions` block is commented out in CMake. They
    test the old plugin's internals. **Open:** the plan's "revive `tests/regressions/testssdb*`
    against a C API stub" item was not done.
  - **Committed (user request):** cmd-tlm `5eff4bd`; kst-plot (this log and the spec) in the
    commit after `c8c8357d`. Left out: `commands_lib/cmdlist1.json` (from 2026-11-27 10:05, not
    this work) and `ssdb-test/__pycache__/`.
  - Open items:
    - revive the old SSDB regression tests (above);
    - `faults.py` defaults `SSDB_OLD_DATABASE` to the scratchpad build of `583e9cd`; rebuild it
      there (detached worktree) or point the variable elsewhere;
    - the §12.4 "disk-limited server doesn't inflate the window" check is not scripted;
    - the steps scenario was not rerun after the mean-series exemption (its raw-series test still
      passes).
- **Step 7, Kst `SSDB_TIMING`** (2026-11-28):
  - Plugin: `SSDB_TIMING=<file>` writes one JSON line per Kst update: SSDB ms (outermost calls only),
    calls, the slowest call, a per-entry-point breakdown (`by`), frames exposed, and the exposure
    delay (exposure − frame grid time, as the probe). One flag check per call when unset.
  - `ssdb-test/kst_timing.py`: the real Kst offscreen on `ssdb://10.77.0.2:PORT`, the probe's
    presets as curves (heavy: 276 curves in plots of 24, 2 matrices), a private XDG_CONFIG_HOME
    for `general/minimumupdateperiod`. Kst's command line counts from the end only with `-f -1`.
  - **libkst bug, fixed and committed (`e0a1d793`):** a vector whose first consumer registration
    failed (field list not yet from the server: no cached list) cached the failure for good, and
    the curves stopped updating (3 of 14 runs). Test `consumerRegistersOnceTheFieldIsKnown`.
  - Results (`kst-timing-20261128-140951`): light 0.15–0.19 ms per update; heavy 10.3 ms p50,
    11.6 p95, against < 10 ms. File mode runs one update per notification (5/s at 5 Hz frames,
    also with a 33 ms update period): 98–99% of updates expose one frame, 1–2% 0 or 2. Exposure
    delay p95 203–221 ms (the probe's idle latency on this path). Kst RSS heavy 530–590 MB.
  - **Profile (user: "no heroics"):** 84% of the heavy SSDB time was `dirty_ranges`, 31 µs per
    call × 276: `prune_dirty` scanned every consumer (~550 with the raw readers) on every call.
    Now it prunes at most once per batch serial (pruning only frees memory).
    `multi_consumer_dirty_ranges` checks pruning by the next batch. After: **heavy 2.7 ms p50,
    3.1 p95** (dirty 3.4 µs per call, read_vector ~3 µs × 580). Over 10 ms only in the first
    second (the first full read of 276 windows, up to 110 ms). Telemetry 135 pass. Not
    committed.
  - Not covered: repaint time (the log stops at Kst's read), timer mode.
- **Step 8, §12.2 coverage audit** (2026-11-28). Already covered: reference resampler,
  chunk-boundary, resampling, back-fill, decimation, interval cache, frame-count rules, grid at
  3 Hz and epoch scale, multi-consumer dirty ranges, codec fuzzing, boundary and virtual-field
  tests. Gaps filled:
  - metadata change: `history_across_metadata_changes_converts_each_side` (only gain/offset,
    then only the rate hint; history carries each sample with its own metadata, converted on
    both sides);
  - wire volume: `live_mean_wire_volume_one_value_per_block_and_dropout` (one value per complete
    block, none partial, no revisions; the last block before a dropout is sent when the field
    resumes);
  - subscriptions: `fixed_past_ranges_get_no_live_push`,
    `count_from_end_load_does_not_fetch_what_scrolled_out`;
  - two fixed-range skip vectors, same N, different phase (in `decimated_reads_match_reference`);
  - thinning after late samples: **closed (user decision)**. Out-of-order samples within a
    field can't happen (§5.3), and a lagging field still arrives in order, which
    `live_thinning_is_lossless_on_the_grid` covers. Spec §12.2 reworded: the clause is gone, with
    a pointer to the §12.4 routine-lateness test (unchanged; still to run with synth `--lag`;
    the Phase 8 server so far has `lag_fraction` 0);
  - compatibility and boxcar alignment, `ssdb-test/compat_boxcar.py` (`compat-*`): dirwriter
    (old consumer protocol) runs unchanged against the new server; its 5 Hz field matches the
    new path sample for sample (596/596). The SSDB 10-frame mean matches a Kst-style boxcar of
    the dirfile on epoch-aligned blocks (59/59 exact; shifted one block: 0/59). **dirwriter
    findings (user: dirwriter isn't closely tested):** medium fields are written as raw counts
    (gain 0.01 not applied), and high-rate fields' samples are shifted within the frame (37 of
    100 samples for 500 Hz, 75 of 200 for 1 kHz); corrected for that, 400/400 match. The probe's
    own copy verified exactly against the synth (0 bad of 603k). Not chased.
  - flightsim runs against the modified telemetry/database code and dirwriter reads its flight
    database. Its "Duplicate config file all.compress" errors come from its config (the compress
    code is unchanged from master).
  - memory safety: valgrind on testdatavectorstreaming (one "conditional jump on uninitialised
    value" with unsymbolised frames outside the test code, probably a system library),
    testssdbsource (0 errors) and 90 s of the real Kst light session (0 errors). Miri: the 9
    pure FFI tests pass (subscriber matrix buffers, consumer matrix results, error pointer); the
    socket tests can't run under Miri, and valgrind covers those paths.
  - Probe: `dump LABEL` command.
  - Telemetry 139 pass (4 new tests, one extended). Not committed.
- **Step 9, several sessions and databases** (`ssdb-test/multi.py`, `multi-20261128-*`; the Kst
  runner can now give one session sources on several databases). All pass:
  - `kst3`, three Kst processes at once on the clean path: heavy (276 curves) 2.72–2.75 ms per
    update p50, 3.15–3.19 p95; the two light 0.11–0.12 ms; each 5 updates/s, ~98% one frame per
    update, exposure p95 207–215 ms, the same as one session alone. Server RSS 145 → 142 MB.
  - `load2`, two heavy history loads at once on case4-clean: 1.66 + 1.34 Mbit/s = 3.0 Mbit/s
    together (the link; iperf3 ~2.8), loaded in 88 and 109 s (one alone: ~55 s); live latency
    during the loads p95 0.89 / 0.92 s (< 1.2 s), after 0.34–0.37 s; q max 0.73 s, no overload
    warning; both verify exactly (0 bad of 9.9M each).
  - `twodb`, a second database on port 47101 with its own light synth (prefix `b`): one Kst
    session with a source on each, both updating at 5/s with their own records; one probe per
    database, both exact (0 bad of 603k each).
  - Not committed.
- **End of the 2026-11-28 session (handoff).** The user decided not to tie up the development
  laptop for the 24 h soak. They will run lighter tests locally and from bee, set up a dedicated
  client computer, and start step 10 from a new session. The plan's step 10 now holds the soak
  plan and its open questions; spec §12.6 records the dedicated client. The old-server worktree
  moved to `~/ssdb-phase8-store/old-583e9cd` (the scratchpad doesn't survive), and `faults.py`
  defaults to it.
  - (superseded by the 2026-11-29 entry) Next: read "Handoff for the rest of Phase 8" below, then follow the plan's
    "Order for the rest of Phase 8" (user decision, 2026-11-28): short tests that could change
    code first (routine lateness, memory budget), then the remaining measurements, step 12 and
    the kits, a 2–4 h shakedown soak, the 24 h soak on a frozen build, step 11, Phase 9. Ask the
    user step 10's open questions before the shakedown.
  - (older:) Phase 8 steps 10–11: Kst `SSDB_TIMING`, the §12.2 coverage audit,
    multi-session and multi-database runs, the 24 h soak on bee, `ssdb_rewrite_results.md`.

- **2026-11-29: bugs from the user's manual testing (before resuming Phase 8).**
  - **Frame-rate change stopped the vectors** (fixed, kst-plot `37a46dd0`). Changing the rate in
    the configuration dialog restarted the client and dropped its consumers, but each
    `DataVector` kept its consumer id: `DataVector::reset()` (from `resetDataSourceDependents`)
    doesn't release it, so `syncConsumer()` saw an unchanged spec and never re-registered. The
    vectors read NaN until their range changed (the user's "Back one screen" or a restart). Also:
    the new client numbers consumer ids and serials from the start again (a stale id could match
    another consumer; a stale serial hid dirty ranges), and samples per frame weren't recomputed.
    Fix, in the plugin only (libkst API unchanged): the source hands Kst its own stable consumer
    ids mapped to the client's (`Consumer::cid`); `startClient()` registers every consumer again
    under the same ids; the serial Kst sees is `_serialBase` + the client's, kept increasing
    across restarts; spf follows the new rate. New test `frameRateChangeKeepsVectorsLive`
    (5 → 2.5 Hz: new spf, exact values, a decimated vector, live after the change); it fails on
    the old code both ways (spf, and NaN with spf fixed). testssdbsource 6/6, testdatavectorstreaming
    10/10. The user tested it in Kst.
  - **Test pitfall:** fields are discovered when a source opens (spec §5.6), so a test that opens
    a source while the synth is still creating its fields sees a short list. The new test waits
    for the synth's `--ready-file`; the older `liveHistoryDecimationMatricesAndStatus` passes by
    timing.
  - **"Fields missing on bee" was not SSDB.** sc (gigabit-flightcode) never sent StatusTelem or
    LisTelem until a mode change: its first sends fell inside two 1 s limits (sc's send timers
    and `TelemeteredContributor`, which connects only on a `process` ≥ 1 s after creation), and
    status isn't sent while tracking (by design). The laptop seemed fine only because
    `--read-from-disk` served those fields from older runs (their newest data was a day old).
    Fixed and committed by the user in gigabit-flightcode: startup sends with `reinit()`, NaN for
    "no solution", status at every mode change. Lesson: an old store can hide a contributor that
    has stopped writing; check the newest data, not just the field list.
  - No §12.3 measurements this session (targets unchanged from the earlier entries).
  - (superseded by the next entry) Next: read "Handoff for the rest of Phase 8" below, then follow the plan's
    "Order for the rest of Phase 8": (1) routine lateness (synth `--lag-fraction 0.33`, 0.5–2 s;
    back-fill exact, SSDB time per update < 10 ms) and the memory-budget run; (2) the remaining
    measurements, step 12 and the kits; (3) a 2–4 h shakedown soak (ask step 10's open questions
    first); (4) the 24 h soak on a frozen build; (5) step 11, then Phase 9.

- **2026-11-29 (night, user away): Phase 8 order items 1 and 2.** Results in
  `~/ssdb-phase8-results/` (`lateness-*`, `measure-*`, `kst-seq-20261128-221410`). Server: heavy
  mix on disk, 1 h backfill, `--synth-args '--lag-fraction 0.33 --lag-ms 500 --lag-max-ms 2000'`
  (459 of 1402 fields late by 0.5–2 s). Nothing committed.
  - **Instrumentation (no behaviour change):** client `Status` now has `cache_bytes` (in use,
    allocated), `live_window` (H) and `cache_byte_rate`; the probe logs them (`cache_b`,
    `cache_alloc_b`, `h_s`, `cache_bps`), plus dirty ranges per metrics period split by late and
    on-time fields (`dirty_n`, `dirty_depth`), `--trace-dirty LABEL`, and `lag_ms` in `sub`
    events. The plugin's `SSDB_TIMING` record counts the dirty ranges handed to Kst
    (`dirty_ranges`). `run.py server up --synth-args`.
  - **Routine lateness (§12.4): pass.** `ssdb-test/lateness.py late`: a heavy probe (276
    vectors, ~⅓ late) with 11 exact verifies, all 0 bad (5.1 M values), 0 dropped as too late,
    0 out of order; the real Kst heavy session alongside: SSDB time per update p50 2.5 ms, p95
    2.96–3.09 ms, max 3.9 ms after the first second (the first two updates, registration and the
    first full read, 55–73 ms), with ≈272 dirty ranges per update. Run before and after the
    eviction fix below, same figures.
    - Where the dirty ranges come from (`--trace-dirty`): on-time 5 Hz fields get one range per
      update, `[fc−1, fc−1]`, the frame being exposed in that same update (a redundant re-read,
      ~0.8 ms of the 3 ms; it explains `read_vector` ≈ 2 × 276 per update, as in step 7 without
      lag). 500 Hz / 1 kHz fields get `[fc−2, fc−1]`: the newest frame's samples are often still
      in transit when it is exposed (first read: up to ~13 samples wrong at its tail, and the
      whole frame in ~13% of updates), held values until the next update patches them. This is
      §5.3's "live edge, data still in transit: ZOH, revised by back-fill", so by design. Late
      fields' ranges start ~12 frames back (2 s lag).
  - **Memory budget (§8, §12.3): failed, fixed, pass.** `lateness.py budget`: heavy probes,
    3000-frame window, budgets 64 MB (binds H: 243 s) and 4 MB (H at the 60 s floor). H was
    right, but the cache stayed far above max(budget, 60 s × byte rate): eviction ran only now
    and then (4 MB budget: 157 MB held for 30 s after the load, then a sawtooth up to 3× the
    bound). Cause: `Cache::evict` required every consumer of a series to have read the latest
    batch (`last_serial >= serial`), and live batches arrive faster than Kst updates. Also the
    columns never gave memory back (458 MB allocated for 16–50 MB in use).
    - Fix (cmd-tlm `client/cache.rs`): a consumer blocks eviction only while it has an unread
      dirty entry that reaches the evicted part (the frame before the entry's first starts before
      the cut); `Col::drain_front` compacts once the dead front is at least the data (≥ 4096
      items) and shrinks capacity above 2× the data. Test
      `eviction_waits_only_for_unread_changes_it_would_drop` (fails on the old rule).
    - After: 64 MB → cache 63.7–64.3 MiB (bound 64.0; the overshoot is ≤ 1 s of live data between
      the once-a-second evictions, 0.4%), allocated 112–220 MiB; 4 MB → 15.7 MiB (bound 15.8),
      allocated 28–67 MiB. Both exact (10.2 M values each). Probe RSS 180–290 MB (includes its
      own copies of the vectors).
  - **Subscription change → live data (§12.3): pass on case 1 and 3; case 4 open.**
    `ssdb-test/measure.py sub` (light probe; `add` of 5 Hz, 500 Hz, 1 kHz fields and ten-frame
    means; time to the newest frame that should be final shown exactly, at its first sample, the
    field's lag back for late fields):
    - case1-veth 85–99 ms, case3-uoft 82–99 ms (targets 250 / 270 ms);
    - case4-clean (RTT 300 ms): probe at 5 Hz, 5 Hz fields 400–489 ms but 500 Hz / 1 kHz fields
      mostly 601 ms (target 551); probe at 30 Hz (target 384 ms): 5 Hz fields 329–336 ms, 500 Hz
      / 1 kHz 436–503 ms. A field with several samples per frame waits up to one frame period
      longer: the subscribe reply carries only the latest sample, and the newest frame's first
      sample comes from history or the next frame's live data. **Question for the user** below.
    - The first version of the criterion (the vector's very last output exact) never passed for
      those fields (the newest frame's tail is in transit) and measured lagged fields by luck;
      replaced.
  - **Opening the 276-field session (§12.3): pass.** `measure.py open` (heavy, 2900-frame
    window): connected 0.11–0.7 s; first live frame shown 0.21 s on case 1 and 3 (the 200 ms
    update period dominates), 1.52 s = 5 RTTs on case4-clean; filled in 2.1 s (case 1), 3.3 s
    (case 3), 52 s at 2.72 Mbit/s (case 4, link-limited); all exact (9.9 M values).
  - **Wire bytes per sample (§12.3, recorded):** `measure.py wire`, noise-bits 8, clean path:
    | type | live B/sample | history B/sample |
    |---|---|---|
    | 5 Hz f64 (100 fields) | 7.93 | 2.38 |
    | 500 Hz u16 (24) | 2.00 | 2.10 |
    | 1 kHz f32 (6) | 2.04–2.21 | 1.70 |
    | 8×8 u16 matrix (2) | 52.5 per matrix | ≈ 25 per matrix |
    Live includes framing and heartbeats (a 5 Hz field sends ~1 sample per batch, so the
    per-field header dominates). History is net of the handshake and field list (57.7 kB for
    1402 fields, measured; idle traffic ≈ 230 B/s).
  - **Disk-limited server doesn't inflate the window (§12.4): scripted, pass.** In the flow
    simulator (`server/flow.rs`, `simulate_full` with a history read rate): 200 Mbit/s LAN, 6 ms
    RTT, history read at 2 MB/s → W within ±50% of 2 MB/s × (RTT + Q_ALLOW) ≈ 1 MB (link-limited
    on the same link: > 4 MB). Test `disk_limited_server_does_not_inflate_the_window`. Not run
    against a real slow disk (no way to throttle reads without root).
  - **`steps` scenario rerun (step 12): pass.** 0 bad of 61.8 M; per phase 91–96% of the netem
    rate; live latency p95 841–1163 ms (max 1.62 s) against the 1.2 s target; no overload
    warning, no disconnects.
  - **Kst update modes (update-mode test):** `kst_timing.py --update-type timer|file` writes a
    vectors-only session file (the command line always gives file mode). Timer and file mode at
    200 ms (= the 5 Hz frame period): 5.0 updates/s, frames per update 0/1/2 (98% one), SSDB
    time p95 3.0 ms, exposure p95 215 ms. Pass for "update rate equal to the frame rate".
  - **Found: Kst's update-period setting never takes effect when read from its config file
    (pre-existing Kst bug, not SSDB).** Qt's INI format writes the group `general` as
    `[%General]` and reads that back as `General`; Kst reads `general/minimumupdateperiod`
    (case-sensitive), so after a restart every `general/*` setting falls back to its default
    (checked with a 10-line Qt program; the user's own `~/.config/kst/application.conf` has
    `minimumupdateperiod=10` under `[%General]`, which Kst ignores). **So every "33 ms / 30 Hz"
    Kst run in this project (step 7, step 9, and tonight's) actually ran at 200 ms.** The probe's
    30 Hz runs are unaffected. The §12.3 "file mode at a 30 Hz Kst update rate" with the real
    Kst is therefore still unmeasured; it needs this fixed (or a way to set the period) first.
  - **Heavy loads on the netem profiles, real Kst at 200 ms (meant as 30 Hz, see above):**
    case3-uoft 2900-frame load: SSDB time p95 18.4 ms during the 3 s load (11 of 74 updates
    over 10 ms, up to 30 ms), 3.2 ms after; case4-clean (52 s load): p95 5.2 ms, 8 of 330 over
    10 ms (10–19 ms), 3.3 ms after. Two causes besides the first update: `read_vector` time
    proportional to the history handed over in that update, and `dirty_ranges` calls taking
    9–16 ms for 276 (normally 1–2 ms), probably the GUI thread waiting on the cache lock while
    the connection thread inserts a large chunk. Exposure delay during the case-4 load p95
    829 ms. **Question for the user** below.
  - **Step 12, old regression tests:** `tests/regressions/testwizardssdb.cpp` revived as
    `tests/core/testwizardssdb.cpp` (in CMake): refused and silent endpoints, edit-away and
    Cancel, late replies after Cancel and an empty database now run against the real database
    on an empty store behind a forwarding proxy (no protocol fixture). 7 pass. The wizard's probe
    and the adopted source connect once each (the prepared state carries the field list, not
    the connection). `legacyDialogsSafelyRejectFailedLoads` is skipped: the matrix / scalar /
    string dialogs now accept an unreachable SSDB address (the rewritten plugin creates it
    disconnected and retrying, §9 item 6) where the old test expected rejection. **Question for
    the user** below. `testdatasourcepreparation` (8) and `testmatrixframecount` (6), which need
    no plugin, also build and pass from `tests/core`. `testssdbmatrix` (old adapter internals
    through a stub of the old C API) is not ported: its cases (failed opening, empty database,
    cancellation, matrices) are covered by `testssdbsource` and the wizard test.
  - **Kits (step 10):** `src/datasources/ssdb/test-kit/`: `README.md` (logs to capture),
    `server.sh` (database + synth: mixes, backfill, lateness, sync period; tested here with a
    probe verify: 0 bad), `make_session.py` (session with three plots and a label showing STATUS,
    CONNECTED and the link scalars; loads and renders with `kst --png`; names need Kst's `\_`
    escaping, and hand-written plot XML fails to load, so it uses Kst's own plot block),
    `checklist-remote.md`, `checklist-interactive.md`.
  - Tests: telemetry 141 (2 ignored), telemetry_c 15, ssdb-synth 3; Kst testdatavectorstreaming 10,
    testssdbsource 6, testwizardssdb 7 (+1 skipped), testdatasourcepreparation 8,
    testmatrixframecount 6.
  - The test server was stopped at the end (`run.py server down`); the heavy store (3 GB) is
    in `~/ssdb-phase8-store/server-heavy`.
  - **Questions for the user (nothing changed for these):**
    1. Subscription latency on case 4 for fields with several samples per frame: up to one frame
       period over the §12.3 target (436–503 ms vs 384 at 30 Hz; 601 vs 551 at 5 Hz). Accept,
       widen the target to "+ one frame period for spf > 1", or change the subscribe reply?
    2. Kst's `general/*` settings bug: fix it in Kst (e.g. read both `general/` and `General/`,
       or rename the group), or leave it out of this project? The 30 Hz real-Kst measurement
       waits on it.
    3. SSDB time per update during heavy loads: 10–30 ms in a few percent of updates (history
       copies, and probably cache-lock waits). Accept for loads, or look at finer locking /
       capping the history handed over per update?
    4. Legacy matrix / scalar / string dialogs with an unreachable SSDB address: accept it as a
       disconnected source (current), or reject like the wizard (old behaviour)?
  - **Next (resume here):** the user's answers to the four questions; then the 30 Hz real-Kst
    run if question 2 is fixed; then order item 3: step 10's open questions to the user (code to
    bee and the client computer, disk on bee, restart period, fsync spikes), `soak.py`, and the
    2–4 h shakedown soak. *(Superseded by the next entry.)*
- **2026-11-29 (day): the user's answers; Kst settings fix; legacy dialogs; `soak.py` started.**
  Paused at the user's request (offline until Monday).
  - **Answers:** (1) case-4 subscription latency for spf > 1 fields: **accepted**. (2) Kst's
    `general/*` settings bug: **fix it** (done, below). (3) SSDB time 10–30 ms during heavy
    loads: **acceptable during loads**. (4) Legacy dialogs: **reject** an unreachable SSDB
    address (done, below). Step 10: code to bee and the client computer by **rsync of the
    working trees**; **heavy mix for the shakedown**, the 24 h mix after checking bee's disk;
    database restart **about every 3 h** (TERM / kill -9 alternately); fsync-stall spikes
    **reported, not failed** (recorded in the plan, step 10).
  - **Kst settings fix** (`src/libkstapp/applicationsettings.cpp`): the settings now live in the
    group `application`; reads fall back to `General/…` (what Qt returns for an old `[%General]`
    file) and `general/…` (non-INI backends), so existing settings carry over (the user's 10 ms
    update period now takes effect). Also fixed: the reference view size and minimum font size
    were saved under `general` but read from `fonts` (old `fonts/` values still read). A
    hand-written `[general]` group is Qt's top-level group, so `kst_timing.py` now writes
    `[application]`. New test `tests/core/testapplicationsettings` (old file read, new values
    saved under `application`).
  - **Tests wrote to the user's own Kst config (found and fixed):** `testssdbsource`
    (`QTEST_MAIN`) and `testwizardssdb` (INI path only, but Kst uses the native format) used
    `~/.config/kst/`. Both now set `XDG_CONFIG_HOME` and the native/INI paths to a temporary
    directory; the new settings test checks its file is in the temporary directory before
    running. `application.conf` was never written (checked by mtime). **`~/.config/kst/data.conf`
    `[SSDB]` holds ~40 leftover test entries** (`127.0.0.1%3APORT\fields=@Invalid()`,
    `localhost%3APORT\fields=…slow_0000…`, random ports) from earlier test runs: harmless, not
    deleted; ask the user before cleaning.
  - **Legacy dialogs reject an unreachable SSDB address:** new `src/libkstapp/dialogsourceloader.
    {h,cpp}` loads a dialog's source by the wizard's rule (a source already in the store is
    reused; a new source of a preparation plugin must prepare, so a refused or silent SSDB
    address is rejected; other sources as before; only the latest request answered). Used by
    the vector, matrix, scalar and string dialogs (vector included for consistency; editing an
    object whose source is loaded but disconnected still works, by reuse). Not changed: the
    change-file and bad-data-source dialogs (still the old path). `legacyDialogsSafelyReject
    FailedLoads` un-skipped (now covers the vector dialog too); new `legacyDialogsAccept
    ReachableDatabase` (prepare, then reuse). testwizardssdb 9 pass; all 6 ctest suites pass.
  - **30 Hz real-Kst runs (now really 33 ms), `kst30-20261129-150241`, partly done:** light,
    command line: 27.3 updates/s, SSDB ms p50 0.07 / p95 0.13 / max 2.8, exposure p95 56 ms.
    Heavy (276 curves), command line: 9.6 updates/s (Kst's own drawing of 276 curves limits
    the rate, not SSDB), SSDB ms p50 1.9 / p95 3.5, 3 of 95 load updates over 10 ms (max 38.5,
    first second), exposure p95 126 ms. **Stopped at the pause:** heavy from a session file
    (file and timer mode) and the case3-uoft / case4-clean heavy loads at 33 ms are still to
    run: `sh` the script `kst_seq3.sh` (copy below) with the heavy server up.
  - **`ssdb-test/soak.py` written, not yet run** (compiles only). `--server local` (the
    `run.py server`) or `--server USER@HOST` (bee: `server.sh` over ssh; the manifest is fetched
    with scp). Probe A heavy direct, 1 h window, verify every 5 min; probe B light via autossh
    (`-M 0`, ServerAlive 5 s × 3) on local port 47201; Kst offscreen heavy (3000 frames,
    200 ms, private config kept across restarts, SSDB_TIMING appended). Faults in rotation
    every `--fault-every-min` (20): sleep, reload, tunnel (ssh child of autossh killed), Kst
    restart; database restarts at `--db-first-h` (1) then every `--db-every-h` (3), TERM / kill
    -9 alternately, lost span [stop − lag − 2 s, stop + 1 s] excluded in every probe. RSS each
    minute (local /proc; `server.sh rss` remotely); summary.json/md with memory first/last
    half hour after warm-up and trend, verifies, latency and spikes (reported), per-fault
    recovery against §10.2 times, deaths. For the shakedown: `--hours 3 --db-every-h 1.5`
    gives restarts at 1 h (TERM) and 2.5 h (kill -9).
  - **`test-kit/server.sh`:** new `restart-db [-k] [-w S]` (database only, same arguments, kept
    in STORE/db.args; prints stop/exit/start ns as JSON) and `rss` (one JSON line). Syntax
    checked only, not yet run.
  - `kst_timing.py`: `source_args(…, host=)` for a remote server.
  - **Next (resume here):** (1) a short local `soak.py --server local --hours 0.5
    --fault-every-min 4 --db-first-h 0.25` to debug it (server `run.py server up --mix heavy
    --synth-args '--lag-fraction 0.33 --lag-ms 500 --lag-max-ms 2000'`); test `server.sh
    restart-db`/`rss` on a local store; (2) finish the 30 Hz Kst runs (`kst_seq3.sh` items 3–6);
    (3) rsync to bee, `server.sh start -m heavy -l`, the 2–4 h shakedown from the laptop at a
    time that suits the user (tell the user when it starts and stops).
  - **Committed at the pause (user request):** kst-plot `def4896f` (Kst settings fix, dialog
    loader, tests) and the commit after it (this log, plan, plugin timing, test kit); cmd-tlm
    `00d1887` (cache eviction fix, probe, scripts, `soak.py`). Not committed (not this
    project's): kst-plot `.github/`, `.vscode/`, `countLines.py`, `devel-docs/*`,
    `sample_data/gyrodata.dat`, `src/datasources/ssdb_old/`; cmd-tlm `commands_lib/cmdlist1.json`.
    Server stopped; heavy store kept in `~/ssdb-phase8-store/server-heavy`.
  - `kst_seq3.sh` (was in the session scratchpad): six `kst_timing.py` runs, all
    `--update-ms 33 --load-s 10 --seconds 90` unless stated: light w1500; heavy w1500; heavy
    w1500 `--update-type file`; heavy w1500 `--update-type timer`; heavy w2900 `--profile
    case3-uoft --seconds 120 --load-s 15`; heavy w2900 `--profile case4-clean --seconds 150
    --load-s 70`.
- **2026-11-30: `soak.py` debugged locally; the 30 Hz Kst runs finished.** The test namespace
  was gone after a reboot: `sudo -n ssdb-netem setup` restores it (do this first after any
  reboot). Server: `run.py server up --mix heavy --synth-args '--lag-fraction 0.33 --lag-ms
  500 --lag-max-ms 2000'`, stopped at the end.
  - **`server.sh restart-db` and `rss`** tested on a local light store: SIGTERM and kill -9
    restarts work, the synth reconnects after ~2 s, JSON output as designed.
  - **Soak runs** (`soak-local-20261130-0941` 36 min, `-1018` and `-1035` 15 min; probe A heavy
    1 h window, probe B light via autossh, Kst heavy; faults every 2–4 min):
    - Every fault recovered within its §10.2 time: database SIGTERM / kill -9: probes connected
      in 1.9–4.1 s, Kst live in 1.4–3.4 s; tunnel (autossh): 0.8–1.2 s; reload: probe A's 1 h
      heavy window refilled in 3.7–4.8 s; Kst restart: live 0.5–5.5 s after start (fast when
      warm, cached field list); sleep: probe A stayed connected through a 30 s SIGSTOP (the
      server did not drop it, unlike `faults.py`'s light-session row) and was live at once.
    - Exact: 0 wrong values in every verify of the first and third runs (A: 495 M and 247 M
      values). The second run's 387 k "wrong" values were all inside the first run's lost-write
      spans, which it did not know about (soak bug, fixed below).
    - Latency outside faults and verifies: p50 107–149 ms, p95 188–217 ms; 0 spikes over 1 s
      not explained by a fault or a verify.
    - Memory: probe A's cache sits at its 256 MB budget (H ≈ 973 s, as predicted); probe A RSS
      ~1.7–2.3 GB is the probe's own copies of 62 M values and allocator retention. Kst
      540–630 MB, probe B 41–75 MB, synth 5 MB. The restarted database grows 55 → 260 MB over
      12 min (cache warm-up): the shakedown's first 3 h cycle will show whether it levels off.
  - **`soak.py` fixes:** pass checks treated 0.0 s as missing (`x or 99`); sleep no longer
    requires a seen disconnect; exposures timed by the following metrics sample, and "live"
    counted only after a reconnection; Kst restart timed from the new process (the old one
    writes records while stopping); lost-write spans kept with the store (`losses.json`
    locally, as `faults.py`; on bee via ssh) and excluded by every later run; spikes split into
    fault / verify / other (the probe's verify runs on its update thread and stalls it ~7 s per
    62 M values: a probe artefact); memory judged by restart cycle for the database, Kst and
    probe A (end-of-cycle levels, first vs last, and trend), by first/last half hour otherwise.
  - **30 Hz real-Kst runs finished** (`kst30-20261130-105152`, server with routine lateness):
    heavy session file, file mode and timer mode: 18.5 updates/s (Kst's own per-update work
    limits it), SSDB ms p50 0.62, p95 1.2 after the load; during the load 5 and 2 updates over
    10 ms (max 32). Heavy with plots, 2900 frames: case3-uoft 6.7 updates/s (drawing 276 curves),
    p95 1.35 ms after the load, 11.3 during it (6 of 102 over 10 ms, max 51); case4-clean 6.6
    updates/s, p95 1.41 after, 2 of 499 over 10 ms during it; exposure p95 165 ms (case 3), 309
    ms (case 4). Over 10 ms only during loads (accepted, question 3). With the light session
    (Saturday) Kst ran at 27.3 updates/s. **Order item 2 is complete.**
  - **Next (resume here):** order item 3: rsync both working trees to bee (the user chose
    rsync), build `database` and `ssdb-synth` there, `server.sh start -m heavy -l` (port
    47123), then from the laptop `soak.py --server cbn@bee.astro.utoronto.ca --hours 3
    --db-every-h 1.5` (restarts at 1 h and 2.5 h), at a time that suits the user. (Committed
    later that day: 65b987e5, cmd-tlm 4e63775.)
- **2026-11-30 (afternoon): bee set up; smoke soak; cache byte rate by data time.**
  - Bee: cmd-tlm git-tracked files rsynced (bee's checkout was clean, same branch), the test
    kit to `~/programs/kst-plot/src/datasources/ssdb/test-kit/`; `database` and `ssdb-synth`
    built (release). 33 GB free. `server.sh` start/status/rss/restart-db checked there.
  - Smoke soak from the laptop (LAN, light store, `--no-kst`, 0.3 h, faults every 2 min,
    `~/ssdb-phase8-results/soak-bee-smoke-20261130-1312`): all 8 faults pass (db TERM/KILL
    2.5–3.8 s, tunnel 0.8 s, reload refill 1.7 s, sleep). Its FAIL is not a defect: memory on a
    20-min-old store; "exact" was a manual `restart-db` before the soak (not in `losses.json`),
    re-counted at every verify, plus one verify right after the sleep fault's SIGCONT that judged
    the live edge's held values (§5.3, ZOH until back-fill) as final. Probe fix: a periodic
    verify waits 15 s after the probe sees it was stalled.
  - **Cache byte rate (§8) now per second of data time** (user approved): the wall-time EWMA read
    a stall's catch-up as 715 kB/s (H 3600 → 375 s, half the history evicted). Now `ByteRate`
    in `conn.rs`: decaying sums of live bytes and of the advance of the newest live-pushed
    sample (`Cache::live_newest`), divided; wall time is the span only when bytes come with no
    advance; one sample's span ≤ 600 s; kept across reconnects, a connection's first sample
    only sets the baseline (the first version reset per connection, and a reconnect's first
    second of pushes read as 720 kB/s). Spec §8 says so. Unit tests (`rate_tests`, 6); a local
    SIGSTOP check (light, `--cache-mb 32`, 30 s and 5 s stalls): H 511 s and 33.5 MB
    throughout (before: H to 60 s, 3.9 MB). telemetry 147 tests, Kst ctest 6/6 pass.
  - McMurdo field test (user, 2026-11-30): if tonight's run is clean, local debs for a
    collaborator at McMurdo (Starlink): kst and kst-datasource-ssdb at **3.1.95** (abi-4; above
    master's 3.1.1, below a later PPA 3.2.0), built locally from this branch with UBUNTU-NOBLE's
    `debian/` copied (that branch untouched). His Ubuntu: 24.04 (noble). Which server he uses: due
    from the user. Open: the cache cut is anchored on the server latest time, so
    a far-future timestamp would evict everything (pre-existing; depends on whether the database
    accepts future writes).
  - Committed: cmd-tlm bd12f76 (probe stall fix, `ByteRate`), kst-plot (spec §8, this entry).
    The collaborator runs Ubuntu 24.04 (noble): the debs are noble only.
- **2026-11-30 (evening): 1 h heavy soak on bee (LAN) and three database problems.**
  - Open-file limit: under ssh, bee's soft limit is 1024, and the 1,402-field store failed
    every write with EMFILE (1.4 M log lines, data lost). The database now raises its soft limit
    to the hard limit and rate-limits disk error logs (cmd-tlm 3c6d939); `server.sh` raises it
    too, and `stop` waits for exit (kst-plot e3795df2, 373144da).
  - Framing: `DataStream::recv` lost a partly read frame on the contributor's 50 ms read timeout,
    so the database read junk as a length ("Invalid size: 3221226059") and dropped the contributor.
    It is now resumable, with 3 tests (cmd-tlm 781e85e). A contributor on a lossy link would
    hit this too. The earlier "Invalid size: 34551842" may have been the same bug.
  - Disk sync: one `fdatasync` per field file per period is about 560/s for this mix; bee's
    2012 SSD can't keep up at the default 5 s (backfill at about real time). `-s 30` works
    around it. **Write-up for a new session: `cmd-tlm/database/disk_sync_problem.md`** (not
    committed). Not decided; the user wants to discuss options.
  - 1 h soak (`soak-bee-1h-20261130-1538`, heavy with lateness, `-s 30`, Kst, faults every 10
    min): all 7 faults passed (0.9–4.7 s); A 0 bad of 514 M; Kst 15,067 updates, SSDB ms p50
    1.4, p95 1.8. FAIL parts:
    - Latency p95 5.6 s (disk: the same server with the store in `/dev/shm` gives p95 212 ms
      and no spikes).
    - B had 4 bad values in `slow_0000` in two periodic checks; its final check passed.
      Unexplained, to look at.
    - Memory: `soak.py` flags any large change; the db went *down* across restarts. Fix the
      judge to flag growth only.
  - **Next (resume here, in a new session):** the 8 h run tonight with the store **in RAM**
    (user's decision): on bee `sh ~/programs/kst-plot/src/datasources/ssdb/test-kit/server.sh
    start -m heavy -l -s 30 -d /dev/shm/ssdb-shm -p 47123` (about 9 GB of bee's 16 GB
    `/dev/shm`; only a reboot of bee loses it); then from the laptop `cd ~/programs/ss/cmd-tlm/ssdb-test
    && python3 soak.py --server cbn@bee.astro.utoronto.ca --store /dev/shm/ssdb-shm --hours 8`
    (with Kst; db restarts at 1, 4, 7 h; faults every 20 min). Tell the user when it starts and
    stops. Afterwards: summarise; B's 4 bad values; the memory judge (growth only); the 3.1.95
    noble debs (kst and kst-datasource-ssdb, abi-4); which server the McMurdo collaborator
    uses. The database sync redesign is a separate session (`cmd-tlm/database/disk_sync_problem.md`).

- **2026-12-01: 8 h soak on bee, store in RAM** (`soak-bee-8h-shm-20261130-2206`, 22:06–06:06
  EST; heavy, lateness, `-s 30`, `/dev/shm/ssdb-shm`, Kst; bee's sources = cmd-tlm 86f640c).
  Judged FAIL (exact, memory); faults ok, no crash.
  - Faults 26/26 pass (db TERM 1.6–3.6 s, kill -9 3.6–5.5 s, tunnel 0.8–1.3 s, Kst 0.5 s, reload
    refill ≤ 6.4 s). No process died.
  - Latency with the store in RAM: A p50/p95/p99 133/224/236 ms, B 142/235/255 ms; 0 spikes
    outside faults and verifies (disk run: p95 5.6 s). Kst 143,021 updates, SSDB p50 1.4 ms,
    p95 1.8 ms, max 52 ms. The db's 6 "live overload" warnings are the 6 sleep faults.
  - **Correction (later on 2026-12-01): every wrong value checked is the value of the previous
    sample** (`got` = raw(index − 1), from the synth's formula): the first bad value of each of
    verifies A47, A52, B44, B61, B93. It is one bug: a one-sample shift at a stall or reconnect,
    seen mostly in late fields (B's only late field is `slow_0000`, 502 ms; all A47 fields are
    late). (Second correction: A47 cannot be told apart from lost writes. A write the database
    never got also reads as the previous sample (ZOH), and A47 lies inside the kill's lost span,
    so it may be lost writes, the shift, or both. For the same reason, "report shifted values
    inside lost spans" was dropped from the harness fixes.) The "partial mean" guess below is wrong: B's bad vectors are
    the plain vectors, not `#mean10`. The notes below are as first written.
  - Wrong values, all at a connection break (slow index / 5 Hz = time):
    - A, verify 47 (2,315): 02:06:28.6–29.6, inside the kill -9 lost span. The periodic verify
      (every 5 min from 22:06:30) fell due at 02:06:30, the kill's moment, before `f_db` sent
      `exclude`. Harness race; fix: send `exclude` before the restart, or no verify during one.
    - A, verify 52 (8,522, all field kinds): 02:31:33–34, the instant of the SIGSTOP; this verify
      (due 02:31:30) overlapped the sleep fault. Gone at the next verify without any exclusion,
      so the cache was repaired. A harness overlap, or the client briefly holding wrong values
      after a stall; needs a targeted test (verify during SIGSTOP).
    - B (2, 219, 3): at 3 of the 6 tunnel kills (01:51:25, 03:12:12, 05:53:54), `slow_0000`
      (and once fast_0000, med_0000/1). Each stays wrong until it leaves B's 10 min window: never
      repaired. Same signature as the 1 h run's 4. Wrong values (index + other noise, or a partial
      mean), not gaps. **Real client bug, most likely the last (partial) mean block before a
      disconnect being kept as final.** Reproduce locally with a light means session and a
      tunnel kill.
  - Memory: db goes down at restarts (judge bug, known). probe A 1.3 GB → 2.4 GB in the first
    hour, flat to 4.5 h, a step to 2.78 GB at 5 h, 2.59 GB at the end (+7.6% after warm-up,
    "trend" 52 MB/h): steps, not a steady leak; look at what the steps coincide with.
  - bee: database and synth stopped at 06:08 EST. logind then deleted the store and its logs
    (`RemoveIPC`, see Pitfalls), so the planned check of the stored values at B's bad instants
    could not be run. The db log warnings had been read before: 6 "live overload" (the sleep
    faults), the soak's start-up registration check and the stop.
  - **Next:** the one-sample shift: local repro (late field, repeated tunnel kills, link drops and
    SIGSTOPs, `--trace-dirty` on it; a fresh client's read of the same span shows whether the
    server's data is right), then a client unit test and the fix; the probe labels a wrong value
    that equals a neighbour ("shift −1"); the soak harness fixes (exclude before restart and
    still report shifted values inside lost spans, keep verifies off faults, alert on bad > 0,
    memory judge growth only); a 2 h fault-dense confirmation soak (a tunnel kill every 5 min);
    probe A's RSS steps; then the 3.1.95 noble debs and the McMurdo server question.
  - **Step 1 done (same day): reproduced and found.** Locally (`run.py server up --mix light
    --store tmpfs` with the soak's lateness; a light probe through a TCP forwarder killed and
    restarted; scripts in the session scratchpad `repro/`): 4 of 20 kills at 25 s gave the shift,
    all in `slow_0000` (the only late field), 1–2 samples before the kill; 40 kills at 6 s gave 12
    bad samples. Cause (client): while live, a series' coverage runs to +∞, and `dirty_ranges`
    records what a vector was handed as coverage ∩ need, so frames past a late field's newest
    sample (still in transit, read as ZOH) count as handed. `close()` and the unsubscribe path
    cut coverage back to `newest_live` but not the vectors' `delivered`, and `missing()`
    subtracts `delivered`: the gap (newest_live, subscribe point) was requested only from the
    end of `delivered`, so the late samples were never fetched and those frames never dirtied.
    Same path for the resume event (sleep fault) and db restarts. Fix (cmd-tlm working tree, not
    committed): `Cache::end_live` cuts `delivered` back with coverage, used at both sites. With
    it, 40 kills at 6 s: 0 bad (trace: the gap request starts at `newest_live`). telemetry 147
    and telemetry_c 15 tests pass. Unit test `cache::tests::
    end_live_withdraws_frames_handed_past_the_newest_sample` (fails without the cut-back: the
    gap is not missing); telemetry 148, telemetry_c 15, ssdb-synth 3 pass. Release `ssdb-probe`
    and Kst (plugin, `libtelemetry_c.a`) rebuilt; Kst tests pass (testdatavectorstreaming 10,
    testssdbsource 6, testwizardssdb 9). Left: the harness fixes; the fault-dense confirmation
    soak.
  - Harness fixes (`ssdb-test/soak.py`, not committed): the probes run with `--verify-every 0`
    and the soak sends `verify` itself, never within 60 s after a fault ends
    (`VERIFY_SETTLE_S`) or 90 s before one is due (`VERIFY_CLEAR_S`), and a fault waits for a
    running verify to finish; so no verify falls between a db stop and its `exclude` either. A
    `BAD:` line is logged as soon as a verify finds wrong values, and the 10-minute status line
    adds "BAD so far". The memory judge fails only growth over 10%. Note: with faults less than
    ~2.5 min apart no verify can run (60 + 90 s); use `--fault-every-min` ≥ 4.
    Local shakedown (`soak-local-harness-check`, 20 min, light mix with lateness, faults every
    4 min, db-term at 7 min, Kst, fixed probe): all 5 faults pass; A and B 10 verifies each,
    0 bad; every periodic verify ≥ 60 s after a fault and ≥ 95 s before the next. Its memory
    FAIL (probe A +28%) is the cache filling toward its 256 MB budget in a run too short to
    warm up, not a judgement. The `BAD:` line was checked with a fake verify record. The local server was then taken down and its store deleted.
  - **2 h fault-dense confirmation soak on bee: PASS** (`soak-bee-2h-fix-20261201-0831`,
    08:31–10:31 EST; heavy mix with lateness, `-s 30`, store `/dev/shm/ssdb-shm`; fixed probe
    and Kst; `--fault-every-min 4 --db-first-h 0.5 --db-every-h 1 --verify-every-s 120`). 30 of
    30 faults pass: 7 sleep, 7 reload, 7 tunnel kill, 7 Kst restart, db-term at 0.5 h, db-kill9
    at 1.5 h. **0 bad** over 30 verifies each: A 1.86e9 values checked, B 3.6e7 (the 8 h run had
    bad values after 3 of 6 tunnel kills; 7 clean kills at that rate is ~1%). Latency outside
    faults and verifies p50/p95/p99 A 123/222/233 ms, B 133/232/255 ms; 1 unexplained spike over
    1 s. Kst 35,741 updates, 8 starts, SSDB p50 1.42 ms, p95 1.82 ms. Memory (growth only): db
    −12%, Kst +5%, probe A +1.4% across cycle ends, but A's RSS still steps (1.95 GB at 1.34 and
    1.5 h, 2.51 GB at 1.67 h, 2.22 GB at 1.84 h); still to look at. Database logs copied to
    `bee/` in the results directory before `server.sh stop` (the logind pitfall). They show a
    `live overload: queueing delay ~4.0 s` warning at each sleep fault (the stopped probe A,
    expected), one `Registrar: Cannot receive registration ... end of buffer` at startup, and
    losses.json holds two 5 s spans, one per db restart. synth held 24,858 samples/s, 0 ticks
    over 20 ms. The bee server is stopped.
  - Committed (cmd-tlm): `c29e2a9` (the shift fix, `Cache::end_live`, and its unit test),
    `81df29a` (the soak harness fixes above).

- **2026-12-01: database disk sync redesigned** (cmd-tlm `3c5ce92`; design discussion and full
  results in `cmd-tlm/database/disk_sync_problem.md`, "Outcome"). Cause of the disk runs' 5 s
  latency spikes and of bee's store not keeping up: each chunk write did an `fdatasync` per field
  file (≈ 2,800 per 5 s period with 1,400 fields), each forcing a jbd2 commit and a SATA cache
  flush (≈ 2 ms on the 840, serial on the contributor thread). Decided with the user: no sync on
  the write path; a background `DiskSyncer` (`telemetry/src/disksync.rs`) calls `syncfs()` on
  the store once per `--disk-sync-period` (default 5 s, min 0.1 s), logs slow syncs, errors and
  a 10 min summary, and syncs once more on stop. SIGTERM now shuts down cleanly (`ctrlc`
  `termination` feature): writers closed ("Closed N field(s)"), then the final sync.
  - bee, 840: 600 s backfill 11.8 s (old code could not keep up); disk 1.5% busy (old 93–95%);
    `syncfs` mean 114 ms, max 256 ms; 5 min probe p95 202 ms, 0 bad (RAM store: 212 ms).
  - Laptop `/home` NVMe: the old code fails there too (17% of a 600 s backfill, disk 96% busy).
    The earlier "fine on the laptop" runs used `run.py`'s default `--sync-period 86400` or a
    tmpfs store, so sync never ran. New code: 112 s, CPU-bound.
  - 1 h bee soak on disk (`soak-bee-1h-syncfs-20261201-1823`): PASS, 0 bad, 7/7 faults, 0
    unexplained spikes (the old code's 1 h disk soak had ≈ 4,200).
  - Not addressed (found while reviewing power-loss behaviour; see the doc): the new database id
    file is not synced; a partial trailing index entry fails the whole file; decoded lengths and
    checksums are not checked.

- **2026-12-02: 8 h soak on bee, store on disk: PASS** (`soak-bee-8h-disk-20261201-2129`,
  21:30–05:30 EST; heavy mix with lateness, `-b 3600`, store `~/ssdb-phase8-store/remote` on
  the 840, default 5 s sync; bee's sources = cmd-tlm `3c5ce92`; Kst; faults every 20 min, db
  SIGTERM at 1 h and 7 h, kill -9 at 4 h). Backfill of 93.9 M samples took 179 s.
  - **0 bad**: A 5.88e9 values checked over 95 verifies, B 1.15e8 over 95 (the RAM-store 8 h
    run, before the shift fix: 10,837 and 448).
  - Faults 26/26 pass; db restarts: clients back in 2.3–3.8 s; losses: three ≈ 5 s spans, one
    per restart.
  - Latency outside faults and verifies, p50/p95/p99/max: A 132/221/237/248 ms, B
    140/234/254/286 ms, the same as the RAM-store run (133/224/236/263, 142/235/255/288); 0
    unexplained spikes. Kst 142,986 updates, 6 starts, SSDB p50 2.9 ms, p95 3.3 ms, max 65 ms
    (RAM store: 1.4/1.8 ms).
  - `syncfs` per 10 min window: mean 68–134 ms, max 488 ms (under 10% of the period), 0 errors.
    Each SIGTERM: "Closed 1402 field(s)", final sync, "Database closed" in ≈ 0.1 s.
  - Memory (growth only): db −24%, Kst +9%, probe A +6% (34 MB/h; RAM run 52 MB/h), B and
    synth flat. A's RSS still steps (1.30 → 2.25 GB in the first hour, 2.10–2.57 GB after).
  - db logs (copied to `bee/` in the results directory): 6 "live overload" warnings, one per
    sleep fault (expected), and the start-up `Registrar: Cannot receive registration ... end of
    buffer` (also in the 2 h run; most likely the harness's port check). bee server stopped.
  - The store no longer needs to be in RAM for soaks; the `/dev/shm` pitfall below applies only
    to RAM-store runs.
  - **Next:** probe A's RSS steps; the data-integrity gaps above (if the user wants them now);
    the 3.1.95 noble debs and the McMurdo server question; the 24 h soak; step 11; Phase 9.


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

## Handoff for the rest of Phase 8 (state at the end of 2026-11-28)

### Where things stand
- Branch `ssdb-server-claude` in both repos. Last commits: cmd-tlm `68f1bab`, kst-plot `28ac4b25`;
  the handoff commit follows them. 2026-11-29: kst-plot `37a46dd0` (frame-rate fix), then the
  progress-log entry. Commit only when the user asks.
- Phase 8 steps 1–9 are done (see the session log). Left, in the order set in the plan
  ("Order for the rest of Phase 8"): routine lateness and the memory-budget run; the remaining
  measurements, step 12 and the kits; a 2–4 h shakedown soak; the 24 h soak; step 11
  (`ssdb_rewrite_results.md`); Phase 9.
- Design changes since the plan was written (all in the spec): no automatic degraded mode (§7.6:
  history gate at q > LIVE_LIMIT plus an overload warning); Q_ALLOW 500 ms; §12.3 load latency
  target 1.2 s; fast-link throughput at ~50% of the read rate accepted; BBR not tried; future
  work listed in §14.
- Results so far: see the session log entries for the latency matrix, scenarios, fault rows
  (all 19 pass), Kst timing (heavy 2.7 ms per update), the §12.2 audit and step 9. Step 11
  collects them into `ssdb_rewrite_results.md`.

### Code map
- Rust (ss/cmd-tlm, `telemetry/src/`):
  - `subscriber/{grid,codec,stream_compress,thin,decimate,proto,tunables,reference}.rs`;
  - `subscriber/server/{mod,flow,live,history,tests,bench}.rs` (`flow.rs`: window, q, history
    gate, overload warning);
  - `subscriber/client/{mod,cache,conn,intervals,tests}.rs`;
  - `diskstore/{live,range}.rs`, `database.rs`;
  - C API: `telemetry_c/src/subscriber.rs` → `telemetry_c/c/flightapi.h` (cbindgen).
- Kst: `src/datasources/ssdb/ssdbsource.{h,cpp}` (incl. `SSDB_TIMING`),
  `src/libkst/{datasource.h,datavector.*,datamatrix.*}`, tests in `tests/core/`
  (`testdatavectorstreaming`, `testssdbsource`). `tests/regressions/` is commented out in CMake
  (its SSDB tests predate the rewrite).
- Test tools (ss/cmd-tlm): `ssdb-probe` (Kst-like client, JSONL; stdin commands
  `network_changed`, `reset`, `verify`, `mark`, `cap`, `exclude A_NS B_NS`, `add`, `remove`,
  `dump LABEL`, `quit`; `--log-attempts`), `ssdb-synth` (deterministic contributor; `--prefix`,
  `--lag-fraction`, `--lag-ms`, `--backfill`, `--manifest`, `--ready-file`).
- Harness (`ssdb-test/`, stdlib Python):
  - `run.py`: `server up|down|status` (database + synth in the netns, state in
    `~/ssdb-phase8-results/server.json`), `latency` (profile matrix), `scenario NAME…`;
  - `scenarios.py` (liveshare, steps, longload, overload, outages), `faults.py` (the 19 fault
    rows), `kst_timing.py` (real Kst offscreen with `SSDB_TIMING`; `run_kst()`), `multi.py`
    (step 9), `compat_boxcar.py` (dirwriter and boxcar), `client_profile.py` (eu-stack),
    `profiles.py` (netem profiles, time-based bursts), `ssdb-netem` (the root wrapper's source);
  - results go to `~/ssdb-phase8-results/<run>-<time>/`; stores to `~/ssdb-phase8-store/`.

### Building and running
- Rust: `cd ss/cmd-tlm && cargo test --release -p telemetry -p telemetry_c -p ssdb-synth`
  (telemetry 139, telemetry_c 15, ssdb-synth 3). `cargo build --release` for the binaries
  (`database`, `ssdb-synth`, `ssdb-probe`, `dirwriter`, …). The 10 `commands_lib` failures are
  pre-existing.
- Kst: `cd kst-plot/build && cmake -DKST_BUILD_TESTS=ON .. && cmake --build .` (rebuilds
  `libtelemetry_c.a` via cargo); tests `QT_QPA_PLATFORM=offscreen ./bin/testdatavectorstreaming`
  (10) and `./bin/testssdbsource` (5).
- Kst command line for a session: `kst ssdb://HOST:PORT -f -1 -n FRAMES -y FIELD …` (`-f -1`
  counts from the end; `-n` alone reads frames 0 … N−1). `kst_timing.py` builds these.
- Server: `database -R <root> --read-from-disk --port <P>`; tunables via `SSDB_TUNE_<NAME>`
  (durations `<NAME>_MS`), e.g. `run.py server up --tune Q_ALLOW_MS=300`.
- The old (pre-rewrite) server for the `old-server` fault row: detached worktree
  `~/ssdb-phase8-store/old-583e9cd`, built there (see `faults.py`).

### Environment (development laptop)
- Privileged steps only through `sudo -n /usr/local/sbin/ssdb-netem` (NOPASSWD rule): netns
  `ssdb-srv`, server address 10.77.0.2, veth paths A/B, netem `set/clear`, `link up|down`,
  `path A|B`, `drop on|off [port=N]`, `exec -- CMD` (runs as the user in the netns).
- openssh-server, autossh and iperf3 are installed; `run.py` starts an unprivileged sshd in the
  netns for `--via ssh`. `perf` is disabled; profile with `eu-stack` through `ptraceable.py`
  and an unstripped build (`CARGO_PROFILE_RELEASE_STRIP=none
  CARGO_PROFILE_RELEASE_DEBUG=line-tables-only`, `--target-dir target/prof`).
- The test server may still be running (`run.py server status`; `server down` stops it).
- bee: `cbn@bee.astro.utoronto.ca`, Ubuntu 24.04.5, 8 cores, 31 GB, rustc 1.100; inbound 47123,
  52345, 61234 open; avoid PCP's 4330 and 44321–44323. TCP connect from the laptop 27 ms.

### Pitfalls met
- `pkill -f` can match the invoking shell: use PID files.
- A store in `/dev/shm` on bee vanishes when the server stops: logind's `RemoveIPC=yes` (Ubuntu
  default) deletes a user's `/dev/shm` files once the user has no sessions left, and the sessions
  of the nohup'd database and synth (and the soak's tunnel) are what keep `cbn` present. Lost the
  8 h soak's store and db logs on 2026-12-01. Before `server.sh stop`, copy the logs (and do any
  checks on the store), or `loginctl enable-linger cbn` on bee, or use a tmpfs outside `/dev/shm`.
- Contributor writes are asynchronous: wait for the field's latest stored sample before
  history checks (`wait_for_latest` in `server/tests.rs`).
- A database stop loses the contributor writes in flight (0.2–0.8 s; no acknowledgement in the
  contributor protocol). Fault runs exclude those spans and keep them in the server's
  `losses.json`, since later windows can cover them.
- The database refuses a contributor message of tens of MB ("Invalid size"); the synth now
  catches up in ≤ 1 s pieces after a stall. A real contributor that batches a long backlog
  would hit the same.
- `ssdb-netem drop port=P` also drops the synth's loopback connection inside the netns.
- simple_logger writes to **stdout**; `RUST_LOG` module filters aren't parsed (use
  `--log-attempts`).
- A field that stops writing never has its final decimated block pushed live (§5.4).
- Fields are discovered when a source opens (§5.6): tests must wait for the synth's `--ready-file`.
  A `--read-from-disk` store keeps serving fields a contributor no longer writes.
- Headless Kst: after `UpdateManager::doUpdates`, call `viewItemUpdateFinished()`.
- dirwriter (not closely tested, per the user) writes medium fields as raw counts and shifts
  high-rate samples within the frame; don't use it as an oracle for those.
- kst-plot untracked files that are not part of this work: `.github/`, `.vscode/`,
  `countLines.py`, `devel-docs/*` (2 files), `sample_data/gyrodata.dat`, `src/datasources/ssdb_old/`.
  cmd-tlm: `commands_lib/cmdlist1.json`, `ssdb-test/__pycache__/`.

### Open items
- Step 12 items done on 2026-11-29 (regression tests revived in `tests/core`, disk-limited
  check in the flow simulator, timer mode, `steps` rerun). See that entry's four questions.
- The 30 Hz real-Kst update-mode run (blocked on Kst's `general/*` settings bug, question 2).
- valgrind's one unsymbolised "uninitialised value" in `testdatavectorstreaming` (probably a
  system library; not traced).
- New tools since this handoff: `ssdb-test/lateness.py` (late, budget), `ssdb-test/measure.py`
  (sub, open, wire), `kst_timing.py --update-type timer|file`, the kits in
  `src/datasources/ssdb/test-kit/`.
