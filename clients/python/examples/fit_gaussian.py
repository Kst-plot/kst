#!/usr/bin/env python3
"""Fit a gaussian to noisy data, and plot the fit and its residuals.

Makes a noisy peak in Python, gives it to kst, and fits it with kst's
gaussian fit plugin. The fitted curve goes over the data in one plot and the
residuals into a second plot below. The fitted parameters are printed. Any
other fit works the same way (k.lorentzian_fit, k.polynomial_fit, ...): see
the "Plugins" page of the manual.

Connects to the running kst, or starts one (with a window that stays open
after the script ends).
"""
import numpy as np

import pykst as kst

k = kst.connect(start=True)

rng = np.random.default_rng(1)
x = np.linspace(-5, 5, 401)
y = 3 * np.exp(-0.5 * ((x - 0.7) / 1.2) ** 2) + 0.5 + rng.normal(0, 0.1, x.size)

xv = k.editable_vector(values=x, name="x")
yv = k.editable_vector(values=y, name="counts")
fit = k.gaussian_fit(x=xv, y=yv)
k.wait_for_data()   # kst fits in its update cycle; wait before reading results
if fit.error:
    raise SystemExit(f"the fit failed: {fit.error}")

top = k.plot(title="gaussian fit")
top.add(object=k.curve(x=xv, y=yv, color="black", has_lines=False, has_points=True, point_size=3))
top.add(object=k.curve(x=xv, y=fit.fit, color="red", line_width=2))
top.y_label = "counts"

bottom = k.plot(title="residuals")
bottom.add(object=k.curve(x=xv, y=fit.residuals, color="blue"))
bottom.x_label = "x"

for name, value in zip(fit.parameter_names, fit.parameters.values):
    print(f"{name:>8} = {value:.4f}")
print(f"reduced chi^2 = {fit.reduced_chi2.value:.4f}")
