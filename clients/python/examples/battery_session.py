#!/usr/bin/env python3
"""Make a session that starts its own script: battery.kst runs battery_alert.py.

Writes, into DIRECTORY (default: the current directory):

  * battery.dat   the battery's log, which battery_alert.py keeps writing;
  * battery_alert.py, a copy of the script next to this one;
  * battery.kst   a session with a plot of battery.dat, and the script in its
                  session scripts (File > Session Scripts...).

Then open it:  kst DIRECTORY/battery.kst

The first time, kst shows the command and asks: Run Once, Run and Trust, or
Don't Run. "Run and Trust" remembers it for this folder and command, so next
time the session starts the script without asking. kst stops the script when
the session is closed; its output goes to kst's log (Help > Debug Dialog).

kst finds the interpreter on its PATH ("python3"); for pykst to be found, run
kst where Python finds pykst (installed, or PYTHONPATH set).

Usage: battery_session.py [DIRECTORY]
"""
import os
import shutil
import sys

import pykst as kst

directory = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
os.makedirs(directory, exist_ok=True)
data = os.path.join(directory, "battery.dat")
with open(data, "w") as f:
    f.write("0.0 36.0\n")      # columns: time, temperature
shutil.copy(os.path.join(os.path.dirname(os.path.abspath(__file__)), "battery_alert.py"), directory)

k = kst.connect(start=True)
k.clear()
ds = k.data_source(file=data)
t = k.data_vector(data_source=ds, field="Column 1", name="battery time")
temp = k.data_vector(data_source=ds, field="Column 2", name="battery temperature")
p = k.plot(title="Battery temperature", name="Battery temperature")
p.add(object=k.curve(x=t, y=temp, color="red"))
# Relative to the session file's folder, which is also the script's working directory.
k.scripts = [{"command": "python3 battery_alert.py", "restart": "on_crash"}]
session = k.save(os.path.join(directory, "battery.kst"))
print(f"wrote {session}; open it with: kst {session}")
