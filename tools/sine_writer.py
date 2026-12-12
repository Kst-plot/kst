#!/usr/bin/env python3
"""Appends a sine wave to an ASCII file in real time, until ^C (or --seconds).

Columns: time (s), sine. The file is started fresh.

    sine_writer.py                          # 0.1 Hz at 5 Hz to /tmp/sine.dat
    sine_writer.py -f 1 -r 50 data.dat      # 1 Hz sampled at 50 Hz
    sine_writer.py --header data.dat        # a "TIME SINE" header line first
"""
import argparse
import math
import time

parser = argparse.ArgumentParser(description="Append a sine wave to an ASCII file in real time.")
parser.add_argument("file", nargs="?", default="/tmp/sine.dat", help="output file (default /tmp/sine.dat)")
parser.add_argument("-f", "--frequency", type=float, default=0.1, help="sine frequency in Hz (default 0.1)")
parser.add_argument("-r", "--rate", type=float, default=5.0, help="samples per second (default 5)")
parser.add_argument("-a", "--amplitude", type=float, default=1.0, help="amplitude (default 1)")
parser.add_argument("-s", "--seconds", type=float, default=None, help="stop after this long (default: run until ^C)")
parser.add_argument("--header", action="store_true",
                    help='write a "TIME SINE" header line (kst uses it only if the file\'s ASCII settings say so)')
args = parser.parse_args()

with open(args.file, "w") as f:
    if args.header:
        f.write("TIME SINE\n")
    start = time.monotonic()
    n = 0
    try:
        while args.seconds is None or n / args.rate < args.seconds:
            t = n / args.rate
            f.write(f"{t:.6g} {args.amplitude * math.sin(2 * math.pi * args.frequency * t):.6f}\n")
            f.flush()
            n += 1
            time.sleep(max(0.0, start + n / args.rate - time.monotonic()))
    except KeyboardInterrupt:
        pass
print(f"wrote {n} samples to {args.file}")
