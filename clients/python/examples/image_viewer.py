#!/usr/bin/env python3
"""Image viewer: show images computed in Python, and keep updating them.

Shows a NumPy image in kst, sets the initial zoom, then replaces the image
FRAMES times (default 100), as an analysis loop producing new images would.
Zoom and pan in kst while it runs: replacing the data keeps your view, and
the image may change size. kst keeps running when the script ends.

The script uses the kst session named SESSION (default "imgview"), and
starts a kst window under that name if none is running, so running it
again reuses the same window. SESSION may also be a socket path.

Usage: image_viewer.py [FRAMES [SESSION]]
"""
import sys
import time

import numpy as np

import pykst as kst

frames = int(sys.argv[1]) if len(sys.argv) > 1 else 100
session = sys.argv[2] if len(sys.argv) > 2 else "imgview"


def analysis(n):
    """Stands for real image analysis: a drifting interference pattern."""
    y, x = np.mgrid[0:400, 0:500]
    for i in range(n):
        phase = 2 * np.pi * i / 50
        img = np.sin(x / 15.0 + phase) * np.cos(y / 25.0 - phase) + 0.2 * np.random.default_rng(i).random(x.shape)
        yield img.astype(np.float32)      # any numeric dtype works: uint16 from a camera, too


k = kst.connect(session, start=True)
tab = k.add_tab("image")
images = analysis(frames)
# Pixels are 0.1 units; row 0 of the array is at the bottom (y_min).
m = k.editable_matrix(values=next(images), x_min=0, y_min=0, x_step=0.1, y_step=0.1, name="analysed")
im = k.image(matrix=m, palette="grayscale")      # z range: auto by default
p = k.plot(title="analysed image", tab=tab)
p.add(object=im)
p.x_range = (10, 40)                             # the initial view only
p.y_range = (0, 30)

shown = 1
for img in images:
    m.values = img                               # replaces the data; the zoom stays
    shown += 1
    time.sleep(0.05)
print(f"showed {shown} images of {m.width}x{m.height}; view {p.x_range} by {p.y_range}")
