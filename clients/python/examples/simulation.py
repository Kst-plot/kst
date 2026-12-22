#!/usr/bin/env python3
"""A simulation streaming into kst: an IPC data source.

Three damped oscillators, sampled at 1 kHz, go to kst 20 times a second as
groups of complete frames, for SECONDS seconds (default 30). kst plots the
last 10 s of each and shows the source's static scalar and string. The
stream has a connection of its own, so ``k`` stays free for other calls.

Usage: simulation.py [SECONDS]
"""
import sys
import time

import numpy as np

import pykst as kst

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 30.0
hz, rate = 1000, 20               # samples per second, groups per second
per_group = hz // rate
freqs = np.array([0.2, 0.5, 1.3])  # Hz

k = kst.connect(start=True)
s = k.stream("simulation",
             fields=[kst.field("t", quantity="Time", units="s")]
                    + [kst.field(f"x{i}", dtype="f4", quantity="Position", units="m") for i in range(3)],
             scalars={"sample_rate": hz}, strings={"model": "damped oscillators"},
             buffer_frames=10 * 60 * hz)  # keep the last 10 minutes

k.add_tab("simulation")
window = 10 * hz
t = k.data_vector(data_source=s.data_source, field="t", count_from_end=True, num_frames=window)
for i in range(3):
    x = k.data_vector(data_source=s.data_source, field=f"x{i}", count_from_end=True, num_frames=window)
    k.plot(title=f"oscillator {i}: {freqs[i]} Hz").add(object=k.curve(x=t, y=x))

start = time.monotonic()
frame = 0
with s:
    while frame < seconds * hz:
        time.sleep(max(0.0, start + frame / hz - time.monotonic()))
        tt = (frame + np.arange(per_group)) / hz
        x = np.sin(2 * np.pi * freqs[:, None] * tt) * np.exp(-0.02 * tt)
        s.append(t=tt, x0=x[0], x1=x[1], x2=x[2])
        frame += per_group
    s.flush()
    print(f"sent {frame} frames; kst has {s.frame_count}")
k.wait_for_data()
print(f"the plots show the last {t.length} samples")
