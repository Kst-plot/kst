# Interactive examples

Scripts that show kst's live features (protocol sections 10 and 12) and ask you to do
something in the kst window along the way. Unlike the scripts in `examples/`,
they are not run by the tests: they wait for you.

Each connects to the running kst, or starts one (`connect(start=True)`). To
try them with a kst you built, from `clients/python`:

    export KST_BINARY=/path/to/build/bin/kst
    export PYTHONPATH=src
    python3 examples/interactive/notifications.py

| Script | Shows |
|---|---|
| `notifications.py` | `notify`: info, warning (orange), error (red), how long each stays |
| `temporary_objects.py` | `temporary=True`: helpers vanish when the script ends, unless you use them |
| `dialog_conflicts.py` | edit dialogs while a script changes the same object |
| `zoom_events.py` | `watch(ranges=True)`: one event per plot for each zoom, by mouse, keyboard or menu, and in a shared-axis box |
| `watch_view.py` | `watch(ui=True)` with callbacks: zoom and see the ranges a plot shows |
| `event_monitor.py` | an event monitor counting matches in live data; its `A` name kept on save |
| `fit_lorentzian.py` | `action(where="curve")`: zoom on a peak, right-click it, *Fit Lorentzian* fits what is in view (`curve.data`); clicks and zooms as events |
