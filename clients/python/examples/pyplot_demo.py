#!/usr/bin/env python3
"""pykst.pyplot: matplotlib-style plotting, drawn by kst.

Makes one figure (a kst tab) with four subplots: lines with a legend and a
label pinned to a data point, a log axis, error bars and a histogram. Then a
second figure with an image. Saves the first figure as a PNG.

If you know matplotlib.pyplot, the calls are the same. Everything returned is
a pykst object, so what pyplot doesn't cover is a property away (the last
lines). The plots stay in kst, live: zoom them with the mouse.

Usage: pyplot_demo.py [PNG]   (default pyplot_demo.png)
"""
import sys

import numpy as np

import pykst.pyplot as plt

png = sys.argv[1] if len(sys.argv) > 1 else "pyplot_demo.png"
rng = np.random.default_rng(1)
x = np.linspace(0, 10, 500)

plt.figure()

plt.subplot(2, 2, 1)
plt.plot(x, np.sin(x), "r-", label="sin")
plt.plot(x, np.cos(x), "b--", label="cos")
plt.text(3 * np.pi / 2, -1.0, "minimum")  # stays on (3 pi/2, -1) when you zoom
plt.legend()
plt.grid(True)
plt.title("waves")
plt.ylim(-1.5, 1.5)

plt.subplot(2, 2, 2)
plt.semilogy(x, np.exp(x), "k.")
plt.title("exp(x), log y")
plt.xlabel("x")

plt.subplot(2, 2, 3)
xs = np.arange(1, 11)
plt.errorbar(xs, xs ** 1.5, yerr=0.1 * xs ** 1.5, fmt="o", label="data")
plt.title("error bars")
plt.xlim(0, 11)

plt.subplot(2, 2, 4)
plt.hist(rng.normal(0, 1, 5000), bins=40)
plt.title("histogram of N(0,1)")
plt.ylabel("count")

plt.savefig(png)
print(f"saved {png}")

plt.figure()
yy, xx = np.mgrid[-3:3:200j, -3:3:200j]
plt.imshow(np.exp(-(xx ** 2 + yy ** 2)) * np.cos(3 * xx), cmap="spectrum")
plt.title("imshow: row 0 at the top, as in matplotlib")

# Past pyplot: the objects are pykst objects.
p = plt.gca()
print(f"image plot {p.handle}: x {plt.xlim()}, y {plt.ylim()}")   # xlim() waits for the data
plt.show()
