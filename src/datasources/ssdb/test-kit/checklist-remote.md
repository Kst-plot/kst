# Manual remote test: checklist

Server: bee (`cbn@bee.astro.utoronto.ca`; port 47123 is open). Client: Kst at home, or the
dedicated client computer. Optional: a client in Antarctica over Starlink.

## Setup

1. On the server: build `database` and `ssdb-synth` (release), then
   `test-kit/server.sh start -m light -l` (light mix, 1 h of history, routine lateness).
   For a heavy load use `-m heavy` (about 26 GB a day on disk).
2. On the client: `test-kit/make_session.py bee.astro.utoronto.ca:47123 -o remote_test.kst`
   (through a tunnel: `ssh -L 47200:localhost:47123 cbn@bee…`, then
   `make_session.py localhost:47200`).
3. Start Kst with the timing log: `SSDB_TIMING=$HOME/ssdb-timing.jsonl kst remote_test.kst`.
   Optionally run `ssdb-probe` beside it (README, "Logs to capture").

## Checks

| # | Do | Expect |
|---|---|---|
| 1 | Open the session | Label: `STATUS` "connected" within a few seconds; `CONNECTED` 1; `RTT` close to `ping`. The newest data appears first, then history fills backwards. |
| 2 | Watch for 5 min | Plots scroll smoothly, one frame per update. `QUEUE_DELAY` near 0 once history is loaded. No NaN gaps at the live edge. |
| 3 | Watch the late fields | Some curves end up to 2 s short of the others at the right edge, then fill in. No lasting steps or gaps. |
| 4 | Change a vector to 1 sample per 1 frame → per 10 frames with boxcar (Edit vector) | New values within about a second; history reloads newest first. |
| 5 | Widen a vector to 10 min, then 1 h | `THROUGHPUT` rises to near the link rate while history loads; live data keeps updating during the load (no freeze). |
| 6 | Drop the link: Wi-Fi off for 10 s, then on | `STATUS` disconnected, then connected again within a few seconds after the link returns. The gap fills in (back-fill); values held, no NaN, during the outage. |
| 7 | Suspend the laptop 1 min, resume | Reconnects promptly after resume; the gap fills. |
| 8 | Switch networks (Wi-Fi → phone hotspot) | Reconnects without user action. |
| 9 | Through the tunnel: kill the ssh, start it again | `STATUS` explains (connection lost, retrying); reconnects once the tunnel is back. |
| 10 | On the server: `server.sh stop`, wait 30 s, `server.sh start …` (new store) | Kst notices the different database and resets by itself (`STATUS` says why); data reloads. |
| 11 | Reload all data sources (toolbar) | Cache cleared; everything reloads newest first. |
| 12 | Leave it running ≥ 1 h | Kst's memory steady (System Monitor); no growing lag between the plots' right edge and `TIME`. |

Starlink (optional): as above, plus note handovers (about every 15 s), when `QUEUE_DELAY` and
`RTT` jump, and whether any gap stays unfilled.

## Keep

The timing log, Kst's debug log, server logs, probe output if run, your notes with times, and a
screenshot of anything odd. Results go in the progress log (or `ssdb_rewrite_results.md`).
