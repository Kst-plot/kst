#!/usr/bin/env python3
"""Hear about changes to the view, with callbacks (watch(ui=True) / Client.on).

Makes a plot, then prints the ranges the plot shows each time kst says the
view changed: zoom in and out (mouse wheel, drag a box, the zoom menu), resize
the window, switch tabs. The ranges are what the plot shows, also while it
scales itself to the data.

kst merges view changes and reports them at most about 10 times a second, so
a long drag gives a few events, not one per pixel. Runs until Ctrl-C (or for
SECONDS seconds if given).

Usage: watch_view.py [SECONDS]
"""
import sys
import threading

import pykst as kst

k = kst.connect(start=True)
x = k.generated_vector(from_=0, to=100, num_samples=1000, name="view x", replace=True)
e = k.equation(equation=f"sin([{x.handle}]/5)*[{x.handle}]", x=x, name="view y", replace=True)
p = k.plot(title="Zoom me")
p.add(object=k.curve(x=e.x_out, y=e.y_out, color="purple"))
k.wait_for_data()

count = 0


@k.on("ui")
def view_changed(ev):
    global count
    count += 1
    (x0, x1), (y0, y1) = p.x_range, p.y_range
    print(f"view changed (#{count}): x {x0:9.3f} .. {x1:9.3f}   y {y0:9.3f} .. {y1:9.3f}")


@k.on("reset")
def new_session(ev):
    print("kst started a new session: the plot is gone; stopping")
    k.stop()


print(f"Zoom plot {p.handle} in kst ('Zoom me'). Ctrl-C to stop.")
if len(sys.argv) > 1:
    threading.Timer(float(sys.argv[1]), k.stop).start()
k.run_forever()
print(f"{count} view change(s) reported")
