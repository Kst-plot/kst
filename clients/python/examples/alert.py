#!/usr/bin/env python3
"""Alerts: watch live data and say so in kst's status bar when something is wrong.

A pretend battery logs its temperature at 10 Hz to an ASCII file (a thread of
this script plays the battery; with real data it would be some other
program). Every time kst has read new data, the script:

  * warns (orange) when the hottest sample of the last 5 s (kst keeps a
    vector's max up to date) goes above 40 degrees;
  * raises an error (red) once the temperature has stayed above 45 degrees
    for 2 s, however briefly the script looked away (it reads every new
    frame, see pykst.conditions.sustained).

Its helper objects are temporary: they disappear from kst when the script
ends. The plot it makes is not (it stays for you to look at).

Usage: alert.py [SECONDS]   (default 30)
"""
import math
import os
import sys
import tempfile
import threading
import time

import pykst as kst

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 30.0
rate = 10.0
path = os.path.join(tempfile.gettempdir(), "pykst_example_battery.dat")
stop = threading.Event()


def temperature(t: float) -> float:
    # 33 to 39 degrees; at about a third of the run, 2 s warm (over 40), then 3 s hot (over 45).
    hot = seconds / 3
    base = 36 + 3 * math.sin(t / 3)
    if hot - 2 <= t < hot:
        return base + 6
    if hot <= t < hot + 3:
        return base + 14
    return base


def battery() -> None:
    with open(path, "a") as f:
        start = time.monotonic()
        n = 1
        while not stop.is_set() and n / rate < seconds:
            time.sleep(max(0.0, start + n / rate - time.monotonic()))
            f.write(f"{n / rate:.1f} {temperature(n / rate):.2f}\n")
            f.flush()
            n += 1


with open(path, "w") as f:
    f.write(f"0.0 {temperature(0):.2f}\n")      # columns: time, temperature

k = kst.connect(start=True)
ds = k.data_source(file=path)
# What the plot shows: permanent; replace=True reuses them when the script is run again.
t = k.data_vector(data_source=ds, field="Column 1", name="battery time", replace=True)
temp = k.data_vector(data_source=ds, field="Column 2", name="battery temperature", replace=True)
if not k.objects("plot", name="Battery temperature"):
    p = k.plot(title="Battery temperature", name="Battery temperature")
    p.add(object=k.curve(x=t, y=temp, color="red"))
# The script's helper: temporary.
recent = k.data_vector(data_source=ds, field="Column 2", count_from_end=True, num_frames=int(5 * rate),
                       name="alert: last 5 s", temporary=True)
too_hot = kst.conditions.sustained(lambda v: v > 45, temp, seconds=2.0, time=t)

writer = threading.Thread(target=battery, daemon=True)
writer.start()
warned = False
errors = 0
with k.watch(data=True) as w:
    while writer.is_alive():
        ev = w.next(timeout=1.0)             # None after a second without news: check anyway
        if ev is not None and ev.reset:
            print("kst started a new session: stopping")
            break
        if recent.max > 40 and not warned:
            k.notify(f"Battery warm: {recent.max:.1f} degrees", level="warning")
            warned = True
        elif recent.max <= 40:
            warned = False
        for episode in too_hot.update():
            errors += 1
            k.notify(f"Battery above 45 degrees for {episode.duration:.1f} s (since t = {episode.start:.1f} s)",
                     level="error", timeout_ms=0)
            print(f"alarm: above 45 degrees from t = {episode.start:.1f} s")

stop.set()
k.wait_for_data()
for episode in too_hot.update():   # the last frames
    errors += 1
print(f"{errors} alarm(s); hottest {temp.max:.1f} degrees")
