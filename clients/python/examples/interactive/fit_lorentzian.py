#!/usr/bin/env python3
"""Fit what you see: zoom in on a peak, right-click it, choose "Fit Lorentzian".

Adds an entry to the context menu of curves (k.action(..., where="curve")).
When you choose it, kst tells the script which plot and curve you clicked and
what x range the plot shows; the script fetches only the samples in view
(curve.data), fits a Lorentzian to them with kst's fit plugin, and draws the
fit over the data. Fit again after zooming elsewhere: the fit is redrawn in
place (replace=True), not added again.

Also adds a "Clear fit" entry to kst's Scripts menu, and prints each click in
a plot (k.on("click")) and each zoom (k.on("range")).

The menu entries belong to the script: they go away when it ends (Ctrl-C).

Usage: fit_lorentzian.py
"""
import numpy as np

import pykst as kst

k = kst.connect(start=True)

# Two noisy peaks to fit.
rng = np.random.default_rng(2)
x = np.linspace(0, 100, 2001)
y = (5 / (1 + ((x - 30) / 2.0) ** 2) + 3 / (1 + ((x - 70) / 4.0) ** 2)
     + 0.5 + rng.normal(0, 0.15, x.size))
xv = k.editable_vector(values=x, name="peaks x", replace=True)
yv = k.editable_vector(values=y, name="peaks y", replace=True)
data = k.curve(x=xv, y=yv, color="black", name="peaks", replace=True)
if not k.objects("plot", name="Peaks"):
    p = k.plot(title="Zoom on a peak, right-click it, Fit Lorentzian", name="Peaks")
    p.add(object=data)
k.wait_for_data()


@k.action("Fit Lorentzian", where="curve", tooltip="Fits a Lorentzian to the samples in view")
def fit(ev):
    d = ev.curve.data(x_range=ev.x_range)           # only the samples in view
    if len(d["x"]) < 5:
        k.notify("Too few samples in view to fit", level="warning")
        return
    fx = k.editable_vector(values=d["x"], name="lorentz x", replace=True)
    fy = k.editable_vector(values=d["y"], name="lorentz y", replace=True)
    f = k.lorentzian_fit(x=fx, y=fy, name="lorentz", replace=True)
    k.wait_for_data()
    if f.error:
        k.notify(f"The fit failed: {f.error}", level="error")
        return
    c = k.curve(x=fx, y=f.fit, color="red", line_width=2, name="lorentz curve", replace=True)
    if c not in ev.plot.relations:
        ev.plot.add(object=c)
    values = dict(zip(f.parameter_names, f.parameters.values))
    summary = ", ".join(f"{n} = {v:.3g}" for n, v in values.items())
    print(f"fit of {ev.curve.name} on x {ev.x_range[0]:.2f} .. {ev.x_range[1]:.2f}: {summary}")
    k.notify(f"Lorentzian: {summary}")


@k.action("Clear fit", where="menu")
def clear(ev):
    for c in k.objects("curve", name="lorentz curve"):
        c.delete(cascade=True)
    print("fit cleared")


@k.on("click")
def clicked(ev):
    on = f" on {ev.curve.name}" if ev.curve is not None else ""
    print(f"click at x = {ev.point[0]:.3f}, y = {ev.point[1]:.3f}{on} {ev.modifiers or ''}")


@k.on("range")
def zoomed(ev):
    print(f"zoom: x {ev.x_range[0]:.2f} .. {ev.x_range[1]:.2f} ({ev.x_zoom_mode})")


print("Zoom in on a peak, right-click it and choose Fit Lorentzian. Ctrl-C ends.")
k.run_forever()
