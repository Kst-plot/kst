#!/usr/bin/env python3
"""Temporary objects: a script's helpers vanish when it ends, unless you use them.

Creates two temporary vectors, "scratch (temporary)" and "keep me
(temporary)", plus an ordinary one, "ordinary". You make a curve from "keep
me" in kst; then the script ends. Afterwards (it reconnects to check):

  * "scratch" is gone: only the script used it;
  * "keep me" is still there, and no longer temporary: your curve uses it,
    so it became permanent (and is saved with the session);
  * "ordinary" is there, as always.
"""
import time

import pykst as kst

k = kst.connect(start=True)
scratch = k.generated_vector(from_=0, to=1, num_samples=10, name="scratch (temporary)", temporary=True)
keep = k.generated_vector(from_=0, to=10, num_samples=100, name="keep me (temporary)", temporary=True)
ordinary = k.generated_vector(from_=0, to=1, num_samples=10, name="ordinary", replace=True)
print(f"Made {scratch.handle} 'scratch', {keep.handle} 'keep me' (both temporary) and {ordinary.handle} 'ordinary'.")
print(f"  scratch.temporary = {scratch.temporary}, keep.temporary = {keep.temporary}")
socket = k.socket

input(f"\nIn kst, make a curve that uses '{keep.name}' ({keep.handle}) as x or y and put it in a plot\n"
      "(Create > Curve, or the Data Manager). Then press Enter here... ")
print(f"  keep.temporary = {keep.temporary}   (False once your curve uses it)")
k.close()
print("\nDisconnected: kst deletes this script's remaining temporary objects.")

time.sleep(1)
with kst.connect(path=socket) as k2:
    names = {o.name: o for o in k2.objects("vector")}
    print(f"  scratch (temporary): {'still there!?' if 'scratch (temporary)' in names else 'gone'}")
    if "keep me (temporary)" in names:
        print(f"  keep me (temporary): still there, temporary = {names['keep me (temporary)'].temporary}")
    else:
        print("  keep me (temporary): gone (no curve used it)")
    print(f"  ordinary: {'there' if 'ordinary' in names else 'gone!?'}")
