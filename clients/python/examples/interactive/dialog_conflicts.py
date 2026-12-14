#!/usr/bin/env python3
"""Edit dialogs and scripts changing the same object.

Makes a curve, then asks you to open its edit dialog and changes the curve
from the script while the dialog is open:

  1. You have changed nothing in the dialog: its fields follow the script's
     changes silently.
  2. You have edited a field (not applied) and the script changes that same
     setting: a bar in the dialog says which of your edits were also changed
     elsewhere. Your edit is kept until you apply or cancel.
  3. Opening the curve's dialog again brings the open one to the front
     rather than opening a second.
"""
import pykst as kst

k = kst.connect(start=True)
x = k.generated_vector(from_=0, to=10, num_samples=200, name="conflict x", replace=True)
y = k.equation(equation=f"sin([{x.handle}])", x=x, name="conflict sin", replace=True)
c = k.curve(x=y.x_out, y=y.y_out, color="blue", line_width=1, name="conflict curve")
p = k.plot(title="Dialog conflicts")
p.add(object=c)
print(f"Made curve {c.handle} 'conflict curve' (blue, width 1) in a new plot.")


def step(text):
    input(f"\n{text}\n  Press Enter... ")


step(f"Open the edit dialog of {c.handle}: right-click the curve's plot > Edit > {c.handle},\n"
     "or double-click it in the Data Manager. Change nothing in it.")
c.color = "red"
c.line_width = 3
print("  The script set the colour to red and the width to 3: the dialog should show them,")
print("  with no bar.")

step("Now, in the dialog, change the line width (to 5, say) but do not apply.")
c.line_width = 2
c.color = "green"
print("  The script set the width to 2 and the colour to green.")
print("  The dialog should show a bar listing the line width (your edit, also changed here);")
print("  the colour (untouched by you) should have turned green silently. Your 5 is kept.")

step(f"Open the dialog of {c.handle} again the same way as before.")
print("  It should bring the open dialog to the front, not open another.")
print("\nApply or cancel the dialog to finish.")
