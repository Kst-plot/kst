#!/usr/bin/env python3
"""Batch: build plots in a kst without a window, save them, and exit.

The kst is private to this script and exits when the script ends. The
saved session can be opened later (kst FILE), or rendered to an image
without a window:

    kst --headless FILE --png FILE.png --pngWidth 1200 --pngHeight 800

Usage: batch_save.py [FILE]    (default: damped.kst in the current directory)
"""
import sys

import pykst as kst

file = sys.argv[1] if len(sys.argv) > 1 else "damped.kst"

with kst.start(headless=True, keep=False) as k:
    x = k.generated_vector(from_=0, to=20, num_samples=2000)
    for i, damping in enumerate((0.05, 0.1, 0.2)):
        e = k.equation(equation=f"exp(-{damping}*x) * cos(2*x)", x=x, name=f"damping {damping}")
        p = k.plot(title=f"damping {damping}")
        p.add(object=k.curve(x=e.x_out, y=e.y_out))
    k.cleanup_layout(columns=1)
    print("saved", k.save(file))
