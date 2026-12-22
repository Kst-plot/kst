#!/usr/bin/env python3
"""A session script: started by kst when battery.kst is opened (see battery_session.py).

It plays a battery that logs its temperature at 10 Hz to battery.dat (in its
working directory, the session file's folder), and watches the data kst reads:
a warning (orange) in kst's status bar when the last 5 s got above 40
degrees, an error (red) when it stays above 45 for 2 s.

It adds an "Alarms" toggle to kst's Scripts toolbar to mute the alarms.

kst started it with $KST_SESSION set, so pykst.connect() finds that kst. It
runs until kst stops it (the session is closed, or kst quits).
"""
import math
import os
import threading
import time

import pykst as kst

rate = 10.0
stop = threading.Event()


def temperature(t: float) -> float:
    # 33 to 39 degrees, with a hot spell (over 45) of 3 s every minute.
    base = 36 + 3 * math.sin(t / 3)
    return base + 14 if 30 <= t % 60 < 33 else base


def battery() -> None:
    with open("battery.dat", "a") as f:
        start = time.monotonic()
        n = 1
        while not stop.is_set():
            time.sleep(max(0.0, start + n / rate - time.monotonic()))
            f.write(f"{n / rate:.1f} {temperature(n / rate):.2f}\n")
            f.flush()
            n += 1


k = kst.connect()
print(f"connected to kst for {os.environ.get('KST_SESSION_FILE')}")
temp = k.objects(name="battery temperature")[0]
t = k.objects(name="battery time")[0]
recent = k.data_vector(data_source=temp.data_source, field=temp.field, count_from_end=True,
                       num_frames=int(5 * rate), name="alert: last 5 s", temporary=True)
too_hot = kst.conditions.sustained(lambda v: v > 45, temp, seconds=2.0, time=t)
alarms = k.action("Alarms", where="toolbar", checkable=True, checked=True,
                  tooltip="Battery alarms in the status bar")

threading.Thread(target=battery, daemon=True).start()
warned = False
with k.watch(data=True) as w:
    try:
        for ev in w:                          # until kst closes the connection
            if ev.reset:
                break                         # another session was opened: kst stops us anyway
            hot = recent.max
            if hot > 40 and not warned and alarms.checked:
                k.notify(f"Battery warm: {hot:.1f} degrees", level="warning")
            warned = hot > 40
            for episode in too_hot.update():
                print(f"above 45 degrees from t = {episode.start:.1f} s")
                if alarms.checked:
                    k.notify(f"Battery above 45 degrees for {episode.duration:.1f} s", level="error",
                             timeout_ms=0)
    except kst.ConnectionClosed:
        pass
stop.set()
