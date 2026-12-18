#!/usr/bin/env python3
"""An event monitor watching live data, and its short name across save and reopen.

Writes a growing file (a noisy sine, 20 samples a second) and makes an event
monitor in kst for "above 0.9". kst checks every sample itself; the script
only reads the monitor's match count when kst says there is new data, and
reports it. Open the monitor's dialog in kst (Data Manager) to see it, and
its log entries in the Debug Dialog (it logs at warning level).

At the end the script saves the session, opens it again, and checks that the
monitor still has its A handle.

Usage: event_monitor.py [SECONDS]   (default 20)
"""
import math
import os
import random
import sys
import tempfile
import threading
import time

import pykst as kst

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 20.0
rate = 20.0
directory = tempfile.mkdtemp(prefix="pykst-monitor-")
path = os.path.join(directory, "signal.dat")
with open(path, "w") as f:
    f.write("0 0\n")


def writer():
    with open(path, "a") as f:
        start = time.monotonic()
        n = 1
        while n / rate < seconds:
            time.sleep(max(0.0, start + n / rate - time.monotonic()))
            t = n / rate
            f.write(f"{t:.2f} {math.sin(t) + random.gauss(0, 0.1):.4f}\n")
            f.flush()
            n += 1


k = kst.connect(start=True)
ds = k.data_source(file=path)
t = k.data_vector(data_source=ds, field="Column 1", name="monitor t")
s = k.data_vector(data_source=ds, field="Column 2", name="monitor signal")
p = k.plot(title="Event monitor: signal > 0.9")
p.add(object=k.curve(x=t, y=s, color="darkgreen"))
monitor = k.event_monitor(expression=f"[{s.handle}] > 0.9", description="signal high",
                          level="warning", log=True, name="signal high")
print(f"Event monitor {monitor.handle}: {monitor.expression}")

thread = threading.Thread(target=writer, daemon=True)
thread.start()
last = 0
with k.watch(data=True) as w:
    while thread.is_alive():
        if w.next(timeout=1.0) is None:
            continue
        m = monitor.matches
        if m != last:
            print(f"  {m} matching samples so far (latest: sample {monitor.last_match})")
            last = m
k.wait_for_data()
print(f"Done: {monitor.matches} matches in {s.length} samples")

kst_file = os.path.join(directory, "monitor.kst")
handle = monitor.handle
k.save(kst_file)
k.open(kst_file)
again = k.objects("event_monitor")
print(f"Saved and reopened {kst_file}: event monitors {[m.handle for m in again]} (was {handle})")
