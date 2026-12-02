# SSDB rewrite — preliminary checks (§14)

Phase 0 results, 2026-11-26. Spec: `ssdb_rewrite_for_latent_links.md`.
Plan: `ssdb_rewrite_plan.md`.

## Test setup

- **Bench:** a throwaway crate outside both repos (scratchpad
  `phase0-bench/`), built against `ss/cmd-tlm/telemetry` at `583e9cd` on
  branch `ssdb-server-claude`. Release build.
- **Machine:** 16 cores, 30 GB RAM.
- **Store:** 784 MB on tmpfs, so every result below is **warm page cache**.
  Cold-disk reads were not measured (no root to drop caches); measure them on
  the university server.
- **Synthetic store:** built with `TimeSeriesWriter`, one 1 s chunk per data
  second, files rolled every 15 min of data time (4 files per field). File
  names are 1 s after the file's first chunk, as with live writes.
  - 1 h of data for 300 fields, the shape of the heavy session:
    - 270 fields at 5 Hz, f64, with 0–5 ms timestamp jitter;
    - 24 fields at 500 Hz, u16 with gain/offset;
    - 6 fields at 1000 Hz, f32.
  - 69.7 M samples in total.
  - Plus 10 sparse fields: one sample every 6 min, each in its own file (as
    after restarts or >1 day gaps), 10 files per field.

## 1. Latest sample ≤ t0, and lookback depth (§5.3, §7.5)

### Finding: no lookback depth is needed

The latest sample ≤ t0 can be found by binary search, using only data
already on disk:
1. Search the field's file list on each file's **first `.idx` entry**: a
   16-byte read, which is the first sample time of the file's first chunk.
   Use this, not the file name. The name is the wall-clock time the file was
   opened, which can be later than samples inside it.
2. Search that file's `.idx` with `pread`.
3. Scan the one chunk found, keeping the last sample ≤ t0 ("last stored wins"
   on ties).

The search relies on per-field time order (§5.3): chunk first-timestamps are
then non-decreasing across chunks and files.

Results:
- **Correctness:** matches a brute-force scan of every sample on 240 random
  queries, covering all four field kinds, before the first sample, and across
  the 10-file sparse fields.
- **Cost:** O(log files + log chunks), independent of how sparse the field is.
  "Beyond the server's lookback depth" therefore never happens, and the only
  cause of "not readable" is `--read-from-disk` being off with t0 older than
  RAM.

| Field kind | Files/field | Proposed: mean / p99 | File opens, preads per lookup | Existing API, cold reader: mean / p99 |
|---|---|---|---|---|
| 5 Hz f64 | 4 | 22 / 31 µs | 3.2, 13 | 52 / 71 µs |
| 500 Hz u16 | 4 | 26 / 35 µs | 3.2, 13 | 63 / 82 µs |
| 1 kHz f32 | 4 | 29 / 42 µs | 3.2, 13 | 76 / 103 µs |
| sparse | 10 | 21 / 28 µs | 4.5, 5.5 | 32 / 45 µs |
| RAM (60 × 1 s chunks, 1 kHz) | – | 21 / 30 µs (existing ZOH path) | – | – |

- **Existing API for comparison:** `read_resampled_interval(1 ns, t0, 1)`.
  It returns no timestamp and is wrong in two ways:
  - before a field's first sample it returns 0, not "none exists" (7 of the
    queries);
  - it hits the restart bug below (1 query).
- **Cost is negligible** at the planned ≤ 10 chunks/s per request. On a cold
  disk it is about 4 file opens and 13 small reads: about 1 ms on an SSD,
  tens of ms on an HDD. Opened handles can be cached per connection.

### Design consequences for Phase 2
- "None exists" ⇔ t0 < the field's first sample time. That is the first
  `.idx` entry of its first file, cached per field at startup. This is
  server-internal; the wire still carries only the flag, as §5.3 says.
- "Not readable" ⇔ `--read-from-disk` is off **and** every RAM chunk starts
  after t0. RAM keeps about 60 s (`max_chunk_age_in_ram`), so **without
  `--read-from-disk` the history is only about 60 s deep**. The README should
  say this.

## 2. Baseline server read rate on localhost (§12.3)

Raw reads of the 300 fields × 1 h, in 60 s windows, `--read-from-disk`:

| Path | Rate |
|---|---|
| Existing protocol over localhost TCP, 1 consumer (`Request::Data(token, 0)`) | **0.87 Msamples/s**, 10 MB/s of stored bytes |
| Existing storage reader in process (`read_last_interval`), 1 thread | 1.3 Msamples/s, 14 MB/s |
| same, 4 threads | 5.0 Msamples/s, 55 MB/s |
| same, 8 threads | 9.7 Msamples/s, 107 MB/s |
| Bulk decode straight from the file format, 1 thread (one read per chunk, slice decode) | **82 Msamples/s, 900 MB/s** |

- **The existing reader is CPU-bound** at about 770 ns per sample. It decodes
  sample by sample through `BufReader`, builds a chrono `DateTime` per sample,
  then filters and copies.
- **The storage itself is about 65× faster.** At 14 MB/s per thread, the
  existing path would make the database the bottleneck on the LAN case
  (~25 MB/s).
  - Phase 2 will add a bulk chunk decoder (whole chunk in one read, slice
    decode to `i64` timestamps and native values) for the new history and
    preceding-sample reads.
  - The existing readers stay as they are.
- **Proposed baseline for "server read rate" in §12.3:** the new server's own
  in-process range-read rate (bulk decode + thinning, no network), measured on
  localhost. The protocol must then deliver ≥ 80% of it end to end.
  - The existing protocol's 0.87 Msamples/s would be a trivially low bar.
  - **Confirmed by the user (2026-11-26).**

## 3. `Registration` variant encoding and old-server behaviour (§7.1)

- **Postcard encodes the variant as a varint index.** Appending a variant
  leaves existing encodings byte-identical:
  - `Consumer("ab")` = `[0, 2, 97, 98]`, with or without the new variant;
  - `Subscriber{version: 1, name: "ab"}` = `[2, 1, 2, 97, 98]`.
- **The old enum rejects the new variant:** decoding it gives
  `Err(SerdeDeCustom)`.
- **An old server closes the socket.** Against an unmodified server, the new
  variant got **EOF after 500 ms**:
  - the accept loop logs "Cannot receive registration" and drops the stream
    (`database.rs:637-643`, log at :641);
  - the 500 ms is the idle sleep;
  - the control `Consumer` registration got its 5-byte `Subscription::Consumer`
    reply.
- §7.1's fallback ("closed during the new handshake → retry with `Consumer` +
  `LatestTime`") therefore works as specified.

## 4. Code facts

### Confirmed by measurement in this phase
- **Accept latency:** a registration on an idle server waits up to 500 ms (the
  accept loop's idle sleep). Measured over 20 registrations: p50 463 ms, max
  500 ms.
- **Restart bug (existing, affects every client).**
  - `TimeSeriesWriter::from_file_list_and_metadata` seeds RAM with the last disk
    chunk via `ChunkReader::get_last_chunk`. That passes
    `end_byte_location = start` (`diskstore.rs:826`), so the chunk is read with
    **metadata only and no samples**.
  - After a restart, a read window lying entirely inside a field's last stored
    chunk is served from that empty RAM copy. Measured:
    - raw reads return **0 samples** where 2–3 exist;
    - resampled reads return **zeros**.
  - It lasts until that field writes again. A field that never writes again is
    masked permanently.
  - **Fix in Phase 2:** read the last chunk in full (end = next offset or EOF).
    §5.2's "latest time recomputed at startup" needs the same full read.
- **Writer per-chunk cost grows with the number of RAM chunks:** writing 2000
  chunks took 2.7 s with all of them retained, against 0.035 s with RAM pruning.
  - Harmless in live use: about 60 chunks are kept (60 s at 1 chunk/s).
  - It would bite a contributor replaying a long backlog quickly.
  - Not fixed; noted only.

### From code reading (exploration, not separately tested)
- **Publish period:** readers see new samples only when the writer publishes a
  snapshot, at most every 200 ms (`min_publish_period`, `diskstore.rs:1043`),
  and each publish clones the live chunk.
  - Live push therefore cannot use snapshots and still meet §2 goal 1 with a
    20 ms send interval.
  - **Decision:** a per-field live tail (write sequence number plus a bounded
    ring), fed in `write_samples`.
- **No per-field write sequence number** exists; one will be added (§7.3).
- **Chunk storage order:**
  - `.idx` holds `(first sample ts, byte offset)`;
  - a chunk's first timestamp is its first sample in arrival order;
  - samples are stored in arrival order, with no sort or de-duplication.
- **Timestamps on the wire:** `TimeStamp` serialises as an RFC3339 string under
  postcard (~30 B). The new protocol uses its own codec.
- **Framing** caps frames at 30 MB (`util/src/lib.rs:42`), above the 4 MB chunk
  ceiling.
- **Already confirmed by the spec reviews, and seen again:**
  - metadata identity ignores `gain_off` and `rate` (`timed.rs:195-214`);
  - `LatestTime` returns arrival time;
  - the accept loop reads `Registration` on the accept thread with a 10 s
    timeout;
  - the server binds only `0.0.0.0`;
  - there is no write timeout after registration;
  - the raw API uses [start, end).

### Incidental issues (recorded; fix only if cheap)
- `--min-chunk-age` is parsed but never applied (`database/src/lib.rs:70-85`).
- The doctest at `database.rs:26` calls a nonexistent
  `Database::start_thread(8080)`.
- `Request::Data` before any `Select` panics under `--debug`
  (`trace!` + `unwrap`, `database.rs:1150`).
- `StreamedConsumer` uses an unbounded channel. Per code reading, its decode
  path may never apply `gain_off`, because the server suppresses the first
  metadata.

## Contradictions with the spec

None. Item 1 removes a "not readable" cause the spec allowed for ("beyond the
server's lookback depth"); the spec already permits that.

## Decisions
- §12.3 read-rate baseline: the new server's in-process range-read rate (bulk
  decode + thinning, no network), measured on localhost. Confirmed by the user
  on 2026-11-26.
