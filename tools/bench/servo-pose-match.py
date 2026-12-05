#!/usr/bin/env python3
"""Find the (shoulder, elbow) pulses that reproduce a pose set by hand.

The servos have no position feedback, so "put it where it is right now" cannot be
read off anything.  It can be looked for: with the servos released, the arm holds
the pose the operator put it in, and that photograph becomes the target.  Every
candidate pair is then driven, photographed, and scored by how different it looks,
so the answer is the pair whose picture is closest to the operator's.

    python tools/bench/servo-pose-match.py --bark 300 450 600 750 --elbow 1950 2100 2250

Lower score is a closer match.  The best few rows are printed with the score so a
narrow second pass can follow.
"""

import argparse
import io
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

COMPARE_SIZE = (320, 240)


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
                              dtype=np.float32)
        except Exception:  # noqa: BLE001 - a busy camera is expected between shots
            if attempt == retries - 1:
                return None
            time.sleep(1.5)
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM10")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--camera", default="http://arturion-x1-cam01.local")
    parser.add_argument("--bark", type=int, nargs="+", required=True)
    parser.add_argument("--elbow", type=int, nargs="+", required=True)
    parser.add_argument("--dwell", type=float, default=0.45)
    parser.add_argument("--reference", help="use this still as the pose to reach instead of taking a new one")
    args = parser.parse_args()

    url = args.camera.rstrip("/") + "/capture"

    with open_port(args.port, args.baud, 0.05) as port:
        drain(port, 0.4)
        send(port, "off")
        drain(port, 0.4)
        if args.reference:
            # A reference taken once and kept on disk is the whole point: the arm does
            # not return to the hand pose after a run, so a fresh target each time
            # would be measured against wherever the last run left the arm.
            target = np.asarray(Image.open(args.reference).convert("L").resize(COMPARE_SIZE),
                                dtype=np.float32)
            print("target taken from {}".format(args.reference))
        else:
            target = grab(url)
            if target is None:
                sys.exit("could not photograph the pose to match")
            print("target captured with every servo released - that is the pose to reach")

        scored = []
        for bark in args.bark:
            for elbow in args.elbow:
                send(port, "servo 1 {}".format(bark))
                drain(port, 0.1)
                send(port, "servo 2 {}".format(elbow))
                drain(port, 0.1)
                time.sleep(args.dwell)
                shot = grab(url)
                if shot is None:
                    continue
                # Counting pixels that differ strongly is far more discriminating than
                # the mean difference: the background fills most of the frame, so an
                # average buries the arm's movement in it.
                score = float((np.abs(shot - target) > 60).sum())
                scored.append((score, bark, elbow))

        send(port, "off")
        drain(port, 0.2)

    scored.sort()
    print()
    print("   score   bark   elbow   (score = pixels unlike the hand pose; 0 is a match)")
    print("  -------  -----  ------")
    for score, bark, elbow in scored[:8]:
        print("  {:>7.2f}  {:>5}  {:>6}".format(score, bark, elbow))
    if scored:
        best = scored[0]
        print()
        print("  closest: bark {} / elbow {} at score {:.2f}".format(best[1], best[2], best[0]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
