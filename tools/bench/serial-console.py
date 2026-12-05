#!/usr/bin/env python3
"""Talk to the firmware's bench console over the USB cable.

The rover is normally driven over Wi-Fi, but the bench is where things break and
a link that dies exactly when it is needed is the reason this console exists.
This script is only a pipe: it sends lines and prints what comes back, so a
joint can be moved while nothing else is running.

    python tools/bench/serial-console.py help
    python tools/bench/serial-console.py "servo 0 1200"
    python tools/bench/serial-console.py --wait 1.5 "servo 0 1050" "servo 0 1500"
    python tools/bench/serial-console.py --interactive

Nothing here decides anything: what the numbers mean (a joint moving versus a
joint jammed against its stop) is read by the person holding the screwdriver.
"""

import argparse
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


def read_until_quiet(port, quiet_s, hard_limit_s):
    """Collects lines until nothing arrives for `quiet_s`."""
    deadline = time.time() + hard_limit_s
    last = time.time()
    out = []
    while time.time() < deadline:
        line = port.readline()
        if line:
            out.append(line.decode("utf-8", "replace").rstrip())
            last = time.time()
        elif time.time() - last > quiet_s:
            break
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM10")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--wait", type=float, default=0.8, help="seconds to listen after each command")
    parser.add_argument("--boot-wait", type=float, default=0.5, help="seconds to listen before the first command")
    parser.add_argument("--interactive", action="store_true")
    parser.add_argument("commands", nargs="*")
    args = parser.parse_args()

    with open_port(args.port, args.baud, 0.1) as port:
        if args.boot_wait > 0:
            for line in read_until_quiet(port, 0.3, args.boot_wait):
                print(line)

        if args.interactive or not args.commands:
            print("type a command, empty line quits", file=sys.stderr)
            while True:
                try:
                    text = input("> ").strip()
                except EOFError:
                    break
                if not text:
                    break
                port.write((text + "\n").encode())
                port.flush()
                for line in read_until_quiet(port, 0.3, max(args.wait, 30.0)):
                    print(line)
            return 0

        for text in args.commands:
            port.write((text + "\n").encode())
            port.flush()
            for line in read_until_quiet(port, args.wait, max(args.wait, 120.0)):
                print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
