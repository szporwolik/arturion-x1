#!/usr/bin/env python3
"""Find out which PCA9685 channel actually moves which joint.

The firmware believes channel 0 is the base, 1 the shoulder, 2 the elbow and so
on, but that is only true if the servo leads are plugged into the board in that
order. A joint that answers on the wrong channel moves the wrong thing, and a
channel with no load on it sits at a few hundred milliamps doing nothing, which
looks exactly like a jammed joint.

This script drives one channel at a time to two pulses and compares camera
stills: the fraction of the picture that changed and the box of the yellow arm.
Big change = that channel moves the arm; no change + current = that channel is
pushing something that cannot move.

    python tools/bench/servo-channel-map.py
    python tools/bench/servo-channel-map.py --channels 1 2 --pulses 900 2100
    python tools/bench/servo-channel-map.py --keep      # keep the stills

The camera must be pointed at the arm; with it aimed elsewhere every row reads
zero and means nothing.
"""

import argparse
import os
import re
import sys
import tempfile
import time
import urllib.request

import numpy as np
from PIL import Image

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


def send(port, command, settle_s):
    port.reset_input_buffer()
    port.write((command + "\n").encode())
    port.flush()
    time.sleep(settle_s)
    return port.read_all().decode("utf-8", "replace")


def arm_current(text):
    match = re.search(r"arm\s+[\d.]+ V\s+(-?\d+) mA", text)
    return int(match.group(1)) if match else None


def grab(url, path):
    with urllib.request.urlopen(url, timeout=20) as answer:
        data = answer.read()
    with open(path, "wb") as handle:
        handle.write(data)
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.int16)


def arm_box(image):
    """Box and centre of the yellow arm, in pixels, or None if nothing is yellow."""
    r, g, b = image[:, :, 0], image[:, :, 1], image[:, :, 2]
    yellow = (r > 90) & (g > 75) & (b < 0.75 * g) & (r > b + 35) & (g > b + 20)
    rows = np.where(yellow.any(axis=1))[0]
    cols = np.where(yellow.any(axis=0))[0]
    if rows.size == 0 or yellow.sum() < 500:
        return None, int(yellow.sum())
    return (int(cols[0]), int(rows[0]), int(cols[-1]), int(rows[-1])), int(yellow.sum())


def changed(before, after, threshold=25):
    delta = np.abs(after - before).sum(axis=2)
    return float((delta > threshold).mean())


def describe(box):
    if box is None:
        return "-"
    x0, y0, x1, y1 = box
    return f"x {x0:4d}-{x1:4d} y {y0:4d}-{y1:4d} mid {(x0 + x1) // 2:4d},{(y0 + y1) // 2:4d}"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM10")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--camera", default="http://arturion-x1-cam01.local", help="base address of the navcam")
    parser.add_argument("--channels", type=int, nargs="+", default=[0, 1, 2, 3, 4, 5])
    parser.add_argument("--pulses", type=int, nargs=2, default=[900, 2100], help="the two pulses compared")
    parser.add_argument("--settle", type=float, default=1.5, help="seconds between a command and its still")
    parser.add_argument("--keep", action="store_true", help="keep the stills for the eye")
    args = parser.parse_args()

    capture_url = args.camera.rstrip("/") + "/capture"
    workdir = tempfile.mkdtemp(prefix="servo-channel-map-")
    print(f"stills in {workdir}")

    rows = []
    with open_port(args.port, args.baud, 0.2) as port:
        time.sleep(0.3)
        port.read_all()
        for channel in args.channels:
            send(port, "off 0", 0.2)
            send(port, "off 1", 0.2)
            send(port, "off 2", 0.2)
            send(port, "off 3", 0.2)
            send(port, "off 4", 0.2)
            send(port, "off 5", 0.2)
            time.sleep(0.4)
            rest = grab(capture_url, os.path.join(workdir, f"ch{channel}-rest.jpg"))
            rest_box, rest_pixels = arm_box(rest)

            poses = []
            for pulse in args.pulses:
                text = send(port, f"servo {channel} {pulse}", args.settle)
                image = grab(capture_url, os.path.join(workdir, f"ch{channel}-{pulse}.jpg"))
                box, pixels = arm_box(image)
                poses.append((pulse, image, box, pixels, arm_current(text)))
            send(port, f"off {channel}", 0.2)
            time.sleep(0.3)

            first, second = poses
            rows.append(
                (
                    channel,
                    rest_box,
                    rest_pixels,
                    first,
                    second,
                    changed(rest, first[1]),
                    changed(rest, second[1]),
                    changed(first[1], second[1]),
                )
            )
            print(f"ch{channel} done", flush=True)

    print()
    print(f"{'ch':>3} {'rest':<36} {'changed by ' + str(args.pulses[0]):>16} "
          f"{'changed by ' + str(args.pulses[1]):>16} {'between':>8}  {'arm mA':>10}")
    for channel, rest_box, rest_pixels, first, second, c1, c2, c12 in rows:
        current = f"{first[4]}/{second[4]}" if first[4] is not None else "-"
        print(f"{channel:>3} {describe(rest_box):<36} {c1 * 100:15.1f}% {c2 * 100:15.1f}% {c12 * 100:7.1f}% {current:>10}")
        print(f"    {args.pulses[0]:>4} us: {describe(first[2])}  ({first[3]} px)")
        print(f"    {args.pulses[1]:>4} us: {describe(second[2])}  ({second[3]} px)")

    if not args.keep:
        for name in os.listdir(workdir):
            os.unlink(os.path.join(workdir, name))
        os.rmdir(workdir)
    return 0


if __name__ == "__main__":
    sys.exit(main())
