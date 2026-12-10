#!/usr/bin/env python3
"""Live data: plot a file while it is being written.

Writes a 0.1 Hz sine, sampled at 5 Hz, to an ASCII file for SECONDS seconds
(default 60), while kst shows the last 40 s of it, scrolling. kst re-reads
the file as it grows; the script does nothing to make the plot update.

Usage: live_sine.py [SECONDS]
"""
import math
import os
import sys
import tempfile
import time

import pykst as kst

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 60.0
rate = 5.0                       # samples per second
path = os.path.join(tempfile.gettempdir(), "pykst_example_sine.dat")

with open(path, "w") as f:
    f.write("0.0 0.0\n")         # columns: time, sine
    f.flush()

    k = kst.connect(start=True)
    k.add_tab("live")
    ds = k.data_source(file=path)
    t = k.data_vector(data_source=ds, field="Column 1", count_from_end=True, num_frames=200)
    s = k.data_vector(data_source=ds, field="Column 2", count_from_end=True, num_frames=200)
    p = k.plot(title="0.1 Hz sine, last 40 s")
    p.add(object=k.curve(x=t, y=s, color="red"))

    start = time.monotonic()
    n = 1
    while n / rate < seconds:
        time.sleep(max(0.0, start + n / rate - time.monotonic()))
        x = n / rate
        f.write(f"{x:.1f} {math.sin(2 * math.pi * 0.1 * x):.6f}\n")
        f.flush()
        n += 1

k.wait_for_data()
print(f"wrote {n} samples; the plot shows the last {s.length}")
