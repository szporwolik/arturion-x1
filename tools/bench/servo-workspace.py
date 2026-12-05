#!/usr/bin/env python3
"""Map the arm's reachable set: one joint at a time tells you nothing.

The shoulder's usable range depends on the elbow, because folding the forearm
shortens the lever the shoulder has to hold. Measuring either joint on its own
therefore finds the *ends* of a range and says nothing about what the middle can
do - which is why this tool steps shoulder and elbow together over a grid and
records what the arm rail says at each pair.

    python tools/bench/servo-workspace.py
    python tools/bench/servo-workspace.py --elbow 400 2700 400 --shoulder 300 2700 400
    python tools/bench/servo-workspace.py --settle 2.0 --release 0.5 --json map.json

Read the matrix as:

    .  free        under 120 mA      the joint holds the pose without effort
    o  loaded      120-350 mA        it holds, and it is working
    #  straining    350-700 mA       near stall; do not leave it there
    !  stalled      over 700 mA      it cannot hold this pose at all

The two joints are released between poses (``--release``) so one measurement does
not warm the servo for the next and so every pose starts from the arm hanging
loose. Both channels are released again when the run ends - but check with ``off``
if the script is interrupted, because a pose left energised is exactly the thing
this table is trying to warn about.

Every pulse is bounded by the firmware's per-channel window: a pulse outside it is
refused and the row will read as if nothing happened. Widen the window first with
``win <id> <min> <max>`` in the console (RAM only) if a test needs to go further.
"""

import argparse
import json
import re
import sys
import time

try:
    import serial
except ImportError:
    sys.exit("pyserial is missing: python -m pip install pyserial")

SHOULDER = 1
ELBOW = 2


def open_port(name, baud, timeout):
    """Open the bench console without touching DTR/RTS.

    pyserial asserts both lines when it opens a port, and on this board that
    resets the ESP32: the first seconds of commands land in the bootloader and
    are lost. Starting with both lines low keeps the rover running.
    """
    port = serial.Serial()
    port.port = name
    port.baudrate = baud
    port.timeout = timeout
    port.dtr = False
    port.rts = False
    port.open()
    return port


def send(port, command, wait):
    port.reset_input_buffer()
    port.write((command + "\n").encode())
    port.flush()
    time.sleep(wait)
    return port.read_all().decode("utf-8", "replace")


def arm_current(text):
    # The console answers a servo write with "... chip says 400 us, arm 13 mA".
    match = re.search(r"arm\s+(-?\d+) mA", text)
    return int(match.group(1)) if match else None


def symbol(mA):
    if mA is None:
        return "?"
    if mA < 120:
        return "."
    if mA < 350:
        return "o"
    if mA < 700:
        return "#"
    return "!"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM10")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--shoulder", type=int, nargs=3, default=[300, 2700, 400],
                        metavar=("FROM", "TO", "STEP"))
    parser.add_argument("--elbow", type=int, nargs=3, default=[400, 2700, 460],
                        metavar=("FROM", "TO", "STEP"))
    parser.add_argument("--settle", type=float, default=1.8, help="seconds a pose is held before it is read")
    parser.add_argument("--release", type=float, default=0.4, help="seconds both joints are let go between poses")
    parser.add_argument("--abort-ma", type=int, default=1200, help="stop the run above this current")
    parser.add_argument("--json", default=None, help="write the matrix to this file as JSON")
    args = parser.parse_args()

    shoulders = list(range(args.shoulder[0], args.shoulder[1] + 1, args.shoulder[2]))
    elbows = list(range(args.elbow[0], args.elbow[1] + 1, args.elbow[2]))

    rows = {}
    with open_port(args.port, args.baud, 0.25) as port:
        time.sleep(0.3)
        port.read_all()
        for elbow in elbows:
            row = {}
            for shoulder in shoulders:
                send(port, f"servo {SHOULDER} {shoulder}", 0.05)
                text = send(port, f"servo {ELBOW} {elbow}", args.settle)
                mA = arm_current(text)
                row[shoulder] = mA
                print(f"  elbow {elbow:4d}  shoulder {shoulder:4d}  {mA if mA is not None else '?':>5} mA  {symbol(mA)}",
                      flush=True)
                send(port, f"off {SHOULDER}", 0.02)
                send(port, f"off {ELBOW}", args.release)
                if mA is not None and mA > args.abort_ma:
                    print(f"  stopped: {mA} mA is over --abort-ma {args.abort_ma}")
                    rows[elbow] = row
                    break
            else:
                rows[elbow] = row
                continue
            break
        send(port, f"off {SHOULDER}", 0.05)
        send(port, f"off {ELBOW}", 0.05)

    print()
    header = "elbow\\shoulder " + " ".join(f"{value:>5d}" for value in shoulders)
    print(header)
    for elbow, row in rows.items():
        cells = " ".join(f"{symbol(row.get(value)):>5}" for value in shoulders)
        print(f"{elbow:>14d} {cells}")
    print()
    print("legend: . free  o loaded  # straining  ! stalled   (see the docstring)")

    if args.json:
        with open(args.json, "w", encoding="utf-8") as handle:
            json.dump({"shoulders": shoulders, "elbows": list(rows.keys()), "rows": rows}, handle, indent=2)
        print(f"written to {args.json}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
