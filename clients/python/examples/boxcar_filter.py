#!/usr/bin/env python3
"""Smooth a noisy signal with a boxcar filter, then change the filter.

Gives kst a noisy sine computed in Python, filters it with kst's boxcar
low-pass filter plugin, and plots the raw and filtered signals together.
Then it widens the boxcar: the width is a scalar input given as a number,
so setting it again changes the same scalar and kst recomputes the filter
(and the plot). Prints how far the filtered signal is from the clean sine.

Connects to the running kst, or starts one (with a window that stays open
after the script ends).
"""
import numpy as np

import pykst as kst

k = kst.connect(start=True)

rng = np.random.default_rng(2)
t = np.linspace(0, 10, 1000)
clean = np.sin(t)
tv = k.editable_vector(values=t, name="t")
v = k.editable_vector(values=clean + rng.normal(0, 0.3, t.size), name="noisy")

f = k.boxcar_low_pass_filter(vector=v, samples=25, stages=2)

p = k.plot(title="boxcar low-pass filter")
p.add(object=k.curve(x=tv, y=v, color="gray"))
p.add(object=k.curve(x=tv, y=f.output, color="red", line_width=2))
p.x_label = "t"


def report():
    k.wait_for_data()   # kst filters in its update cycle; wait before reading
    if f.error:
        raise SystemExit(f"the filter failed: {f.error}")
    middle = slice(100, -100)   # away from the ends, where the boxcar runs off the data
    rms = np.sqrt(np.mean((f.output.values - clean)[middle] ** 2))
    print(f"{int(f.samples.value)} samples, {f.stages} stages: rms error {rms:.3f}"
          f" (noise {np.std(v.values - clean):.3f})")


report()
f.samples = 50      # changes the same hidden scalar; kst recomputes
report()
