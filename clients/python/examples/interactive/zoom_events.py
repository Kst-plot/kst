#!/usr/bin/env python3
"""Zoom events: one event per plot for each zoom, however you zoom.

Makes a tab with three plots: "alone" on its own, and "top" and "bottom" in a
shared-axis box that shares x. Then prints every zoom kst reports
(``watch(ranges=True)``), numbered, with the plot and the ranges it shows now.

Try, with the mouse over a plot:

* the mouse: drag a box, the wheel, Ctrl+wheel;
* the keyboard: arrows (scroll), Shift+arrows (zoom one axis), + and -,
  M (zoom to the data), R (back to the previous zoom), N (normalize x to y);
* the menu: right-click a plot, Zoom;
* the shared-axis box: zoom x in "top" and "bottom" follows, so each zoom
  gives two events, one per plot. "alone" gives one.

Zooms close together are merged, so a long drag or a fast wheel gives a few
events, not one per step. Runs until Ctrl-C (or for SECONDS seconds if given).

Usage: zoom_events.py [SECONDS]
"""
import sys
import time

import pykst as kst

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else None

k = kst.connect(start=True)
k.add_tab("zoom events")
x = k.generated_vector(from_=0, to=100, num_samples=2000, name="zoom x", replace=True)
sine = k.equation(equation=f"sin([{x.handle}]/3)", x=x, name="zoom sine", replace=True)
ramp = k.equation(equation=f"[{x.handle}]*cos([{x.handle}]/7)", x=x, name="zoom ramp", replace=True)

alone = k.plot(title="alone")
alone.add(object=k.curve(x=sine.x_out, y=sine.y_out, color="purple"))
top = k.plot(title="top")
top.add(object=k.curve(x=sine.x_out, y=sine.y_out, color="blue"))
bottom = k.plot(title="bottom")
bottom.add(object=k.curve(x=ramp.x_out, y=ramp.y_out, color="darkgreen"))
k.cleanup_layout(columns=1)
box = k.shared_axis_box(plots=[top, bottom], share_x=True, share_y=False)
k.wait_for_data()

names = {alone.handle: "alone", top.handle: "top", bottom.handle: "bottom"}
print(f"Plots: alone {alone.handle}, top {top.handle}, bottom {bottom.handle} "
      f"(top and bottom share x in {box.handle}). Zoom away; Ctrl-C to stop.")

count = 0
end = time.monotonic() + seconds if seconds else None
try:
    with k.watch(data=False, ranges=True) as w:
        while end is None or time.monotonic() < end:
            ev = w.next(timeout=0.5)
            if ev is None:
                continue
            count += 1
            name = names.get(ev.plot.handle, ev.plot.handle) if ev.plot else "?"
            print(f"{count:4d}  {name:6s}  x {ev.x_range[0]:9.3f} .. {ev.x_range[1]:9.3f} ({ev.x_zoom_mode})"
                  f"   y {ev.y_range[0]:9.3f} .. {ev.y_range[1]:9.3f} ({ev.y_zoom_mode})")
except KeyboardInterrupt:
    pass
print(f"{count} zoom events")
