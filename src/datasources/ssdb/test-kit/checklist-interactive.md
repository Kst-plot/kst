# Interactive test: checklist (spec §12.5)

Use the local test server (`ss/cmd-tlm/ssdb-test/run.py server up`, at `ssdb://10.77.0.2:47100`)
or the remote one (`server.sh`). **Person** steps need eyes and hands; **agent** steps are scripts
and log analysis (the agent runs them and reports).

| # | Area | Who | Do | Expect |
|---|---|---|---|---|
| 1 | Wizard | person | Data wizard; type `ssdb://HOST:PORT` | Field list within 5 s (or a clear "timeout" / "connection refused"). Fields have units and rates. Count-from-end preselected sensibly. |
| 2 | Wizard, bad address | person | `ssdb://nosuchhost:1` and a closed port | Fails fast with a reason; no hang. |
| 3 | Config dialog | person | Datasource config: frame rate 5 → 2.5 Hz | Note that it reloads; vectors keep updating at the new rate (samples per frame follow). |
| 4 | Cache budget | person + agent | Set 4 MB, reload; agent checks memory | H shrinks to the 60 s floor; Kst memory doesn't grow (agent: `lateness.py budget` covers the cache itself). |
| 5 | Newest-first fill | person | Open a 1 h count-from-end vector on a slow link (agent sets netem `case4-clean`) | The right end fills first and the fill moves left; live data keeps scrolling meanwhile. |
| 6 | Back-fill | person | Watch late fields (server with lateness) | Right edge fills in within ~2 s; no gaps left. |
| 7 | Reload | person | Reload all data sources | Clears and refetches newest first; `STATUS` stays connected. |
| 8 | Purge | person | Data manager → Purge after deleting plots | Unused vectors go; the source stops fetching for them (agent: `THROUGHPUT` drops). |
| 9 | STATUS label | person | Label with `[STATUS]`; stop the server, start it again | Text goes connecting / disconnected with a cause, then connected. |
| 10 | Sleep and resume | person | Suspend the laptop 1 min | Reconnects promptly after resume (logind hook); gap fills. |
| 11 | Responsiveness | person + agent | Heavy session (276 curves); widen all to 1 h at once | GUI stays responsive (menus, zoom) during the load. Agent: `SSDB_TIMING` shows SSDB time per update < 10 ms after the first second. |
| 12 | Timer mode | person | Datasource dialog: update type Timer | Updates continue at the update period; no stall switching back to File. |
| 13 | Matrices | person | Image of `img_0000` following the last frame | Updates each frame; a fixed frame loads on demand. |
| 14 | Overload | person + agent | Agent sets `slow-clean` (0.3 Mbit/s) with the heavy session | `STATUS` warns that live data doesn't fit the link; history pauses; thinning the vectors clears it. |
