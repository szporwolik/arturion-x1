"""Does one silent connection keep the picture from everybody else?

Finding 4 in docs/review-2026-12-07.md: while a viewer was streaming, a newcomer was
only put into a `pending` slot and nothing else happened with it until it sent
something or hung up. There was no deadline on that slot, so a client that opened the
port and stayed quiet held it for as long as it liked: viewer C could not take the
picture while viewer A was streaming and quiet B was still connected. On a rover that
runs all day an orphaned connection like that is inevitable - a phone that loses Wi-Fi
mid-handshake leaves one behind.

The camera now reads at most one request line from a newcomer (bounded by
STREAM_REQUEST_MAX), takes over only when that line asks for /stream, answers
anything else with 404, and closes a socket that stays quiet for
STREAM_REQUEST_TIMEOUT_MS.

The scenario is A (watching), B (connected, says nothing), C (asks for /stream).
Each viewer reads in its own thread, the way a real panel does, so the camera's
frame loop is never blocked by a socket nobody drains.

    python cam-pending.py --host arturion-x1-cam01.local [--budget 6000] [--verbose]
"""

import argparse
import json
import socket
import threading
import time
import urllib.request


def status(host):
    with urllib.request.urlopen(f'http://{host}/status', timeout=10) as response:
        return json.loads(response.read().decode('utf-8'))


class Silent:
    """A TCP connection to the stream port that never sends a request."""

    def __init__(self, host, port=81):
        self.sock = socket.create_connection((host, port), timeout=5)

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


class Viewer(threading.Thread):
    """A viewer that asks for /stream and reads everything, like the panel does."""

    def __init__(self, host, label, port=81):
        super().__init__(daemon=True)
        self.label = label
        self.frames = 0
        self.bytes = 0
        self.error = None
        self.stopped = False
        self.first_frame_at = None
        self.started_at = time.time()
        self.sock = None
        try:
            self.sock = socket.create_connection((host, port), timeout=5)
            self.sock.sendall(b'GET /stream HTTP/1.1\r\nHost: ' + host.encode()
                              + b'\r\nConnection: close\r\n\r\n')
            self.sock.settimeout(0.2)
        except OSError as exc:
            self.sock = None
            self.error = str(exc)

    def run(self):
        buffer = b''
        while not self.stopped and self.sock is not None:
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                continue
            except OSError as exc:
                self.error = str(exc)
                break
            if not chunk:
                break
            self.bytes += len(chunk)
            buffer += chunk
            found = buffer.count(b'\xff\xd8')
            if found:
                self.frames += found
                if self.first_frame_at is None:
                    self.first_frame_at = time.time() - self.started_at
            buffer = buffer[-2:]

    def wait_first_frame(self, timeout):
        """Seconds until the first frame, or None if none came in time."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            if self.first_frame_at is not None:
                return self.first_frame_at
            if self.error is not None:
                return None
            time.sleep(0.02)
        return None

    def frames_since(self, count):
        return self.frames - count

    def close(self):
        self.stopped = True
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--host', default='arturion-x1-cam01.local')
    parser.add_argument('--budget', type=float, default=6000.0,
                        help='how long C may wait for the picture, in ms')
    parser.add_argument('--verbose', action='store_true')
    args = parser.parse_args()
    host = args.host

    before = status(host)
    print(f"camera {before['fw']}, uptime {before['uptime']} s "
          f"(last reset: {before.get('reset', '?')}), zoomOk {before.get('zoomOk')}")

    a = Viewer(host, 'A')
    a.start()
    first = a.wait_first_frame(5.0)
    print(f"A watching: first frame after {None if first is None else round(first * 1000)} ms")

    # B opens the port and says nothing at all.
    b = Silent(host)
    print('B connected and silent')
    time.sleep(1.0)

    # C asks for the picture while A is watching and B is still quiet. Newest viewer
    # wins, so C takes the port - the question is how long it has to wait for it.
    c = Viewer(host, 'C')
    c.start()
    waited = c.wait_first_frame(args.budget / 1000.0)
    print(f"C: first frame after {None if waited is None else round(waited * 1000)} ms")

    a_after = a.frames
    time.sleep(0.5)
    print(f"A after the takeover: {a.frames - a_after} frames in 0.5 s, "
          f"error {a.error!r}")

    c_mark = c.frames
    time.sleep(1.5)
    c_kept = c.frames - c_mark
    print(f"C keeps streaming with B open: {c_kept} frames in 1.5 s")

    during = status(host)
    print(f"uptime now {during['uptime']} s (was {before['uptime']} s)")
    if args.verbose:
        print(f"  A: {a.frames} frames, {a.bytes} bytes, error {a.error!r}")
        print(f"  C: {c.frames} frames, {c.bytes} bytes, error {c.error!r}")

    b.close()
    c.close()
    a.close()
    time.sleep(0.5)

    failures = 0

    def check(ok, what):
        nonlocal failures
        print(f"{'  ok  ' if ok else 'FAIL  '} {what}")
        if not ok:
            failures += 1

    print('')
    check(first is not None and first < 2.0, 'the first viewer got a picture promptly')
    check(waited is not None and waited * 1000.0 <= args.budget,
          f'the newest viewer took the port within {args.budget:.0f} ms')
    check(c_kept > 3, 'and kept it while the silent socket stayed open')
    check(a.frames - a_after <= 2,
          'the old viewer was told the stream ended instead of being left hanging')
    check(during['uptime'] >= before['uptime'], 'the camera did not restart')
    check(during.get('reset') == before.get('reset'), 'and reports the same reset reason')

    print('\nPASS' if failures == 0 else f'\nFAILED ({failures})')
    return 0 if failures == 0 else 1


if __name__ == '__main__':
    raise SystemExit(main())
