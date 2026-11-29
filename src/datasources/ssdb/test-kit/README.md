# SSDB test kit (spec §12.5)

Two manual tests of the SSDB datasource, for a person at the keyboard:

- **Remote test** (`checklist-remote.md`): Kst at home against a database on a remote server
  (bee, or the McMurdo Starlink client as an option), over the real internet path. The link
  scalars are on screen throughout.
- **Interactive test** (`checklist-interactive.md`): the GUI paths that scripts don't cover
  (wizard, config dialog, Reload, Purge, sleep and resume, responsiveness).

Files:

| File | What |
|---|---|
| `server.sh` | Starts and stops the database and `ssdb-synth` on the server (`server.sh start -m light -l`). |
| `make_session.py` | Writes a Kst session for a server address: three plots (5 Hz raw; 500 Hz and 1 kHz at full rate; ten-frame means) and a label with `STATUS`, `CONNECTED` and the link scalars. |
| `checklist-remote.md` | Steps, what to look for, and the logs to keep. |
| `checklist-interactive.md` | Interactive checks, split between the person and the agent. |

The automated tests (netem profiles, fault rows, soak) are in `ss/cmd-tlm/ssdb-test/`.

## Logs to capture

- Server: `STORE/db.log`, `STORE/synth.log` (`server.sh` prints STORE), and the database's
  memory now and then: `ps -o rss= -p $(cat STORE/db.pid)`.
- Kst: start it with `SSDB_TIMING=$HOME/ssdb-timing.jsonl kst remote_test.kst`. Each line is
  one Kst update: SSDB time (ms), frames exposed, dirty ranges, delay from frame to display.
  Kst's own log: Help → Debug Dialog → Log, saved as text.
- Optional exact check: copy `STORE/manifest.json` from the server and run
  `ssdb-probe --host H --port P --manifest manifest.json --session light --verify-every 60
  --out probe.jsonl` beside Kst. Every `{"ev":"verify"}` line should show `"bad":0`.
- Notes: times of anything odd (link drops, laptop sleep, Wi-Fi changes) in wall-clock time.
