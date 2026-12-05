#!/usr/bin/env python3
"""Map which pair of joint positions the arm can actually hold.

A single joint measured alone says what the servo can do; the arm is posed by two
joints at once, and the pair is what has to work.  The INA219 sees the whole servo
rail, so the only honest reading for a pose is the total with every joint armed
where it belongs.

    python tools/bench/servo-pose.py --values1 1000 1100 1200 --values2 1800 1900 2000

Prints a matrix of settled arm current: low means the pose holds itself, hundreds
of milliamps means at least one joint is stalled against something.
"""

import argparse
import re
import statistics
import sys
import time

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

ARM_RE = re.compile(r"arm\s+([\d.]+)\s*V\s+(-?[\d.]+)\s*mA")


def send(port, text):
    port.write((text + "\n").encode())
    port.flush()


def drain_amps(port, window_s):
    deadline = time.time() + window_s
    amps = []
    while time.time() < deadline:
        raw = port.readline()
        if not raw:
            continue
        found = ARM_RE.search(raw.decode("utf-8", "replace"))
        if found:
            amps.append(float(found.group(2)))
    return amps


def pose_current(port, ch1, us1, ch2, us2, settle_s):
    send(port, "off")
    drain_amps(port, 0.15)
    send(port, "servo {} {}".format(ch2, us2))
    drain_amps(port, 0.10)
    send(port, "servo {} {}".format(ch1, us1))

    time.sleep(settle_s)
    send(port, "stat")
    amps = drain_amps(port, 0.35)
    return statistics.median(amps) if amps else float("nan")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM10")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--ch1", type=int, default=1, help="first channel, printed as rows")
    parser.add_argument("--ch2", type=int, default=2, help="second channel, printed as columns")
    parser.add_argument("--values1", type=int, nargs="+", required=True)
    parser.add_argument("--values2", type=int, nargs="+", required=True)
    parser.add_argument("--settle", type=float, default=0.9, help="seconds to let the pose settle")
    args = parser.parse_args()

    with open_port(args.port, args.baud, 0.02) as port:
        drain_amps(port, 0.4)
        header = "  ch{} \\ ch{}".format(args.ch1, args.ch2)
        header += "".join("{:>9}".format(v) for v in args.values2)
        print(header)
        for us1 in args.values1:
            row = "  {:>9}".format(us1)
            for us2 in args.values2:
                ma = pose_current(port, args.ch1, us1, args.ch2, us2, args.settle)
                row += "{:>9.0f}".format(ma)
            print(row)
        send(port, "off")

    print()
    print("Settled arm current in mA per pose.  Around 20 mA means the pose holds"
          " itself; several hundred means a joint is stalled against something.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
