#!/usr/bin/env python3
"""Move one servo and measure what the arm rail draws while it does.

The bench console reports the arm current at the instant a command answers, and
`stat` reports a peak latched since power-on.  Neither tells whether a joint
fought its way to the new position or gave up against a stop: that needs a
sample train, which this script takes by asking `stat` again every 50 ms.

    python tools/bench/servo-measure.py --id 1 --pct 0 25 50 75 100
    python tools/bench/servo-measure.py --id 0 --us 1100 1500 1900
    python tools/bench/servo-measure.py --id 2 --pct 50 --settle 3.0

The reading is the whole arm rail (all six servos plus their idle draw), so a
second joint under gravity shows up too.  Nothing here decides anything: the
numbers are printed, the person with the screwdriver decides what they mean.
"""

import argparse
import re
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

ARM_RE = re.compile(r"arm\s+([\d.]+)\s*V\s+(-?[\d.]+)\s*mA\s+peak\s+(-?[\d.]+)\s*mA")
MOVE_RE = re.compile(r"\[con\] ch(\d) <- (\d+)% of (\d+)-(\d+) us, chip says (\d+) us")


def drain(port, window_s):
    """Reads whatever the board says during `window_s`, returns (lines, voltages, currents)."""
    deadline = time.time() + window_s
    lines = []
    volts = []
    amps = []
    while time.time() < deadline:
        raw = port.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", "replace").rstrip()
        lines.append(line)
        found = ARM_RE.search(line)
        if found:
            volts.append(float(found.group(1)))
            amps.append(float(found.group(2)))
    return lines, volts, amps


def send(port, text):
    port.write((text + "\n").encode())
    port.flush()


def measure_one(port, command, sample_s, settle_s, isolate):
    """Runs one position command and returns the sample train that followed it."""
    if isolate:
        # The INA219 sits on the whole servo rail, so a second joint left pushing
        # against something would be read as if it were this one. Releasing every
        # channel first means the number belongs to the joint being measured.
        send(port, "off")
        drain(port, 0.12)
    send(port, command)
    lines, volts, amps = drain(port, 0.15)  # the command's own answer

    step = 0.05
    samples = []
    started = time.time()
    while time.time() - started < sample_s:
        send(port, "stat")
        _, v, a = drain(port, step)
        volts.extend(v)
        amps.extend(a)
        samples.extend(a)

    if not samples:
        return None, lines

    move_peak = max(samples)
    tail = samples[-max(1, int(settle_s / step)):]
    settled = sorted(tail)[len(tail) // 2]
    return {
        "peak": move_peak,
        "settled": settled,
        "mean": sum(samples) / len(samples),
        "vmin": min(volts) if volts else 0.0,
        "n": len(samples),
    }, lines


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM10")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--id", type=int, required=True, help="servo channel 0..5")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--pct", type=int, nargs="+", help="percent of the channel window, one or more")
    group.add_argument("--us", type=int, nargs="+", help="raw pulse width in microseconds, one or more")
    parser.add_argument("--sample", type=float, default=2.0, help="seconds of sampling per position")
    parser.add_argument("--settle", type=float, default=0.6, help="seconds at the end counted as settled")
    parser.add_argument("--no-isolate", dest="isolate", action="store_false",
                        help="do not release the other channels before each position")
    args = parser.parse_args()

    if not 0 <= args.id <= 5:
        sys.exit("servo id must be 0..5")

    positions = args.pct if args.pct is not None else args.us
    make = (lambda p: "pct {} {}".format(args.id, p)) if args.pct is not None else (
        lambda p: "servo {} {}".format(args.id, p))

    with open_port(args.port, args.baud, 0.02) as port:
        drain(port, 0.4)  # let anything left over from the last session finish

        rows = []
        for position in positions:
            result, lines = measure_one(port, make(position), args.sample, args.settle, args.isolate)
            if result is None:
                print("{}: no current reading came back".format(position))
                continue
            rows.append((position, result, lines))

        print()
        header = "  unit  peak mA  settled mA  mean mA  bus min V  samples"
        print(header)
        print("  " + "-" * (len(header) - 2))
        for position, result, _ in rows:
            print("  {:>4}  {:>7.0f}  {:>10.0f}  {:>7.0f}  {:>9.3f}  {:>7}"
                  .format(position, result["peak"], result["settled"],
                          result["mean"], result["vmin"], result["n"]))

    print()
    print("peak = highest sample while the joint was moving; settled = median of the last"
          " {} s.".format(args.settle))
    print("low settled (about 15 mA) means the joint holds freely; a settled reading well above"
          " that means it is pushing against something.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
