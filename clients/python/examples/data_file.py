#!/usr/bin/env python3
"""Vectors from a data file, with a histogram and a spectrum.

Writes a small ASCII file (a noisy 5 Hz sine sampled at 100 Hz), reads two
of its columns, and shows the curve, its histogram and its spectrum on a
new tab.
"""
import math
import os
import random
import tempfile

import pykst as kst

# The data: two columns, time and a noisy sine. With the ASCII reader's
# default settings the fields are "Column 1", "Column 2", ...
path = os.path.join(tempfile.gettempdir(), "pykst_example_data.dat")
with open(path, "w") as f:
    for i in range(10000):
        t = i / 100.0
        f.write(f"{t:.2f} {math.sin(2 * math.pi * 5 * t) + random.gauss(0, 0.3):.5f}\n")

k = kst.connect(start=True)
k.add_tab("data file")

ds = k.data_source(file=path)
print("fields:", ds.fields)
t = k.data_vector(data_source=ds, field="Column 1", name="time")
y = k.data_vector(data_source=ds, field="Column 2", name="signal")

curve = k.curve(x=t, y=y, color="darkblue")
hist = k.histogram(vector=y, num_bins=60)
spectrum = k.spectrum(vector=y, sample_rate=100, rate_units="Hz", vector_units="V")

p1 = k.plot(title="signal")
p1.add(object=curve)
p1.x_range = (0, 2)            # the first two seconds

p2 = k.plot(title="histogram")
p2.add(object=k.curve(x=hist.bins, y=hist.counts, has_bars=True, has_lines=False))

p3 = k.plot(title="spectrum")
p3.add(object=k.curve(x=spectrum.frequency, y=spectrum.spectrum))
p3.y_log = True

k.cleanup_layout(columns=1)
k.wait_for_data()
print(f"{y.length} samples, mean {y.mean:.3f}, between {y.min:.2f} and {y.max:.2f}")
