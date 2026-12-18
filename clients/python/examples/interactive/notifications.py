#!/usr/bin/env python3
"""Messages in kst's status bar (Client.notify).

Shows each kind of message in turn, waiting for Enter in between:

  info     plain text, gone after 10 s (the default);
  warning  orange, gone after 3 s; also in kst's log (the Debug Dialog);
  error    red, stays until you click it or another message replaces it;
           also in the log.

Watch the right-hand side of kst's status bar. Moving the mouse over a plot
does not wipe these messages (the mouse position has its own place).
"""
import pykst as kst

k = kst.connect(start=True)


def step(text):
    input(f"\n{text}\n  Press Enter... ")


step("An info message, for the default 10 s.")
k.notify("Hello from a script (info, 10 s)")

step("A warning, for 3 s. Check the log too (Help > Debug Dialog, or the log icon).")
k.notify("Battery warm: 41.2 degrees (warning, 3 s)", level="warning", timeout_ms=3000)

step("An error that stays until clicked (timeout_ms=0). Move the mouse over a plot: it stays.")
k.notify("Battery above 45 degrees for 2.0 s (error, until clicked)", level="error", timeout_ms=0)

step("A new message replaces the one shown (one at a time).")
k.notify("This replaced the error", level="info", timeout_ms=5000)

print("\nkst refuses unknown levels:")
try:
    k.notify("never shown", level="alarm")
except kst.InvalidParams as e:
    print(f"  InvalidParams: {e}")
