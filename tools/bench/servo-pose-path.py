#!/usr/bin/env python3
"""Drive the arm along a path of (shoulder, elbow) pairs and watch what it does.

A parallelogram arm is not two independent joints: moving the shoulder alone drags
the elbow with it, and the forward reach comes from the two moving together.  A
per-channel sweep therefore cannot find "how far forward the arm goes" - only a
path through (bark, elbow) pairs can.

Each pose is set, photographed, and compared with the previous photograph, so the
run shows three things at once: what the servo rail draws, whether the arm actually
changed pose, and whether the change came cheaply.

    python tools/bench/servo-pose-path.py --pose 750,1950 --pose 650,2050 --pose 550,2150

Every pose is given as shoulder,elbow in microseconds.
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

COMPARE_SIZE = (400, 300)
PIXEL_DELTA = 60
FLOOR = 400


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
            return np.asarray(Image.open(io.BytesIO(data)).convert("L").resize(COMPARE_SIZE),
                              dtype=np.int16)
        except Exception:  # noqa: BLE001 - a busy camera is expected between shots
            if attempt == retries - 1:
                return None
            time.sleep(1.5)
    return None


def parse_pose(text):
    parts = text.split(",")
    if len(parts) != 2:
        raise argparse.ArgumentTypeError("a pose is shoulder,elbow - for example 650,2050")
    return int(parts[0]), int(parts[1])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM10")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--camera", default="http://arturion-x1-cam01.local")
    parser.add_argument("--pose", type=parse_pose, action="append", required=True,
                        help="shoulder,elbow in microseconds; repeat for each step")
    parser.add_argument("--dwell", type=float, default=0.5)
    parser.add_argument("--keep", action="store_true")
    args = parser.parse_args()

    url = args.camera.rstrip("/") + "/capture"
    previous = None
    rows = []

    with open_port(args.port, args.baud, 0.05) as port:
        drain(port, 0.4)
        send(port, "off")
        drain(port, 0.3)
        previous = grab(url)
        if previous is None:
            sys.exit("no reference picture")

        for shoulder, elbow in args.pose:
            send(port, "servo 1 {}".format(shoulder))
            drain(port, 0.1)
            send(port, "servo 2 {}".format(elbow))
            drain(port, 0.1)
            time.sleep(args.dwell)
            send(port, "stat")
            amps = []
            deadline = time.time() + 0.35
            while time.time() < deadline:
                raw = port.readline()
                if raw:
                    text = raw.decode("utf-8", "replace")
                    if "[con] arm" in text:
                        tokens = text.split()
                        for index, token in enumerate(tokens):
                            if token == "mA" and index > 0:
                                try:
                                    amps.append(float(tokens[index - 1]))
                                except ValueError:
                                    pass
                                break
            shot = grab(url)
            changed = -1 if shot is None else int((np.abs(shot - previous) > PIXEL_DELTA).sum())
            if shot is not None:
                previous = shot
            current = float(np.median(amps)) if amps else float("nan")
            rows.append((shoulder, elbow, current, changed))

        if not args.keep:
            send(port, "off")
            drain(port, 0.2)

    print()
    print("  bark   elbow   arm mA   changed px   verdict")
    print("  -----  ------  -------  -----------  ------------------------------------")
    for shoulder, elbow, current, changed in rows:
        if changed < 0:
            verdict = "no picture"
        elif current >= 400:
            verdict = "moving but stalled on the rail"
        elif changed < FLOOR:
            verdict = "did not move"
        else:
            verdict = "moved"
        print("  {:>5}  {:>6}  {:>7.0f}  {:>11}  {}".format(shoulder, elbow, current, changed, verdict))
    print()
    print("  Arm mA is the whole servo rail, so keep the other channels in mind; the"
          " cheap rows are the poses this arm can actually hold.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
