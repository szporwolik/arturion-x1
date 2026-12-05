#!/usr/bin/env python3
"""Find where a joint really stops moving, using the rover's own camera.

The arm current is ambiguous: a stalled servo and a loaded servo both draw
hundreds of milliamps, and a joint held by friction tells you nothing at all.
The camera is not ambiguous -- it shows the arm.  This script steps one channel
by a fixed number of microseconds, photographs the arm after each step, and
counts how many pixels changed since the previous photograph.  While the joint
travels the count is large; the moment it stops, the count falls to the noise
floor, and that is the real end of its travel.

    python tools/bench/servo-camera-sweep.py --id 1 --from 1000 --to 2000 --step 100

The stills come from the camera's /capture, which reopens the sensor at full
resolution for each shot; a run of eleven steps therefore takes about fifteen
seconds and nothing else should be moving in front of the arm.
"""

import argparse
import io
import os
import sys
import time
import urllib.request

try:
    import numpy as np
    from PIL import Image
except ImportError:
    sys.exit("numpy and Pillow are needed: python -m pip install numpy pillow")

try:
    import serial
except ImportError:
    sys.exit("pyserial is missing: python -m pip install pyserial")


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

# A still is compared at this size: big enough to see a forearm move, small
# enough that a little camera noise does not add up to a false "moved".
COMPARE_SIZE = (400, 300)
PIXEL_DELTA = 60


def send(port, text):
    port.write((text + "\n").encode())
    port.flush()


def drain(port, window_s):
    deadline = time.time() + window_s
    while time.time() < deadline:
        port.readline()


def grab(url, retries=3):
    for attempt in range(retries):
        try:
            with urllib.request.urlopen(url, timeout=20) as answer:
                data = answer.read()
            image = Image.open(io.BytesIO(data)).convert("L").resize(COMPARE_SIZE)
            return np.asarray(image, dtype=np.int16)
        except Exception as problem:  # noqa: BLE001 - a busy camera is expected
            if attempt == retries - 1:
                print("   camera did not answer: {}".format(problem))
                return None
            time.sleep(1.5)
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM10")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--camera", default="http://arturion-x1-cam01.local")
    parser.add_argument("--id", type=int, required=True)
    parser.add_argument("--from", dest="start", type=int, required=True)
    parser.add_argument("--to", dest="stop", type=int, required=True)
    parser.add_argument("--step", type=int, default=100)
    parser.add_argument("--dwell", type=float, default=0.45, help="seconds to let the joint settle before the shot")
    parser.add_argument("--keep", action="store_true", help="leave the joint at the last position")
    args = parser.parse_args()

    url = args.camera.rstrip("/") + "/capture"
    steps = list(range(args.start, args.stop + (1 if args.step > 0 else -1), args.step))

    previous = None
    first = None
    rows = []

    with open_port(args.port, args.baud, 0.05) as port:
        drain(port, 0.4)
        send(port, "off")
        drain(port, 0.3)
        previous = grab(url)
        if previous is None:
            sys.exit("no reference picture, nothing to compare against")
        first = previous

        for us in steps:
            send(port, "servo {} {}".format(args.id, us))
            drain(port, 0.2)
            time.sleep(args.dwell)
            shot = grab(url)
            if shot is None:
                rows.append((us, -1, -1))
                continue
            changed = int((np.abs(shot - previous) > PIXEL_DELTA).sum())
            from_start = int((np.abs(shot - first) > PIXEL_DELTA).sum())
            rows.append((us, changed, from_start))
            previous = shot

        if not args.keep:
            send(port, "off")
            drain(port, 0.2)

    print()
    print("  channel {}   {} -> {} us in {} us steps".format(args.id, args.start, args.stop, args.step))
    print("      us   vs previous   vs start   what it means")
    print("  ------  ------------  ----------   ------------------------------------")
    floor = 400
    for us, changed, from_start in rows:
        if changed < 0:
            verdict = "no picture"
        elif from_start < floor:
            verdict = "arm is where it started"
        elif changed < floor:
            verdict = "settled - this is the new pose"
        else:
            verdict = "moved"
        print("  {:>6}  {:>12}  {:>10}   {}".format(us, changed, from_start, verdict))

    reached = [us for us, changed, from_start in rows if from_start >= floor]
    print()
    if reached:
        print("  poses that differ from the starting pose: {} us .. {} us".format(min(reached), max(reached)))
    else:
        print("  the arm never left its starting pose - the joint is not moving it")
    print("  floor is {} changed pixels; two quiet stills measured 0.".format(floor))
    return 0


if __name__ == "__main__":
    sys.exit(main())
