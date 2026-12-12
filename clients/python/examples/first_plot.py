#!/usr/bin/env python3
"""A first plot: an equation of a generated x, no data files needed.

Connects to the running kst, or starts one (with a window that stays open
after the script ends). Running it again adds to the same kst.
"""
import pykst as kst

k = kst.connect(start=True)

x = k.generated_vector(from_=-10, to=10, num_samples=1000)
e = k.equation(equation="sin(x) / x", x=x)
c = k.curve(x=e.x_out, y=e.y_out, color="blue", line_width=2)

p = k.plot(title="sin(x)/x")
p.add(object=c)
p.x_label = "x"
p.y_label = "sin(x)/x"

k.wait_for_data()   # kst computes in its update cycle; wait before reading values

print(f"{e.y_out.handle}: {e.y_out.length} samples, max {e.y_out.max:.3f}")
