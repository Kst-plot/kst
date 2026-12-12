#!/usr/bin/env python3
"""Batch export: render plots to PDF and PNG without a display (cron, CI).

Starts a private kst without a window, builds two tabs of plots from data
computed in Python, and writes them as one multi-page PDF, plus one PNG per
tab. Also gets a PNG of a single plot as bytes, without a file. The kst
exits when the script ends. An error in kst (a bad format, a directory that
cannot be written) is raised as an exception.

Usage: batch_export.py [DIRECTORY]    (default: the current directory)
"""
import os
import sys

import numpy as np

import pykst as kst

directory = sys.argv[1] if len(sys.argv) > 1 else "."

with kst.start(headless=True, keep=False) as k:
    t = np.linspace(0, 24, 24 * 60)                                   # a day, by the minute
    rng = np.random.default_rng(0)
    temperature = 20 + 5 * np.sin(2 * np.pi * (t - 9) / 24) + rng.normal(0, 0.3, t.size)
    power = 100 + 40 * (np.sin(2 * np.pi * t / 24) > 0) + rng.normal(0, 3, t.size)

    time_ = k.editable_vector(values=t, name="hours")
    k.rename_tab(0, "Thermal")
    p = k.plot(title="temperature", tab=0)
    p.add(object=k.curve(x=time_, y=k.editable_vector(values=temperature, name="T"), color="red"))
    p.x_label = "hours"

    q = k.plot(title="power", tab=k.add_tab("Power"))
    q.add(object=k.curve(x=time_, y=k.editable_vector(values=power, name="P"), color="blue"))
    k.wait_for_data()

    pdf = k.export(os.path.join(directory, "report.pdf"), tabs="all", size=(800, 600))
    pngs = k.export(os.path.join(directory, "report.png"), tabs="all", size=(1600, 1200))
    plot = k.export(format="png", item=q, size=(400, 0))              # bytes; height keeps the aspect
    print("wrote", ", ".join(os.path.basename(f) for f in pdf + pngs))
    print(f"power plot: {len(plot)} bytes of png")
