"""Hammer the camera with everything the panel can do at once.

Finding 3 in docs/review-2026-12-07.md: frames and driver rebuilds shared a mutex,
but /settings and the end-of-stream quality restore touched the sensor outside it,
so a rebuild could free the driver under those calls. This script is the
"everything at once" case that would expose it: a live stream, a second viewer
taking over, picture settings, size changes and full-resolution stills, for a
minute.

What counts as a failure: any request that stops answering (a deadlock), a stream
that stops delivering frames and never recovers, or an uptime that goes backwards
(the board rebooted). It cannot see a race that happens to lose - it can only show
that hammering the documented paths does not take the camera down.

    python cam-stress.py --host arturion-x1-cam01.local --seconds 60
"""

import argparse
import json
import random
import re
import socket
import threading
import time
import urllib.error
import urllib.request

RESULTS = []
SAMPLES = []


def get(url, timeout):
    started = time.time()
    with urllib.request.urlopen(url, timeout=timeout) as response:
        body = response.read()
        code = response.status
    return code, body, time.time() - started


def get_json(url, timeout):
    code, body, took = get(url, timeout)
    return code, json.loads(body.decode('utf-8')), took


class Stream(threading.Thread):
    """One MJPEG viewer, counting frames the way the panel does."""

    def __init__(self, host, label):
        super().__init__(daemon=True)
        self.host = host
        self.label = label
        self.frames = 0
        self.error = None
        self.stop_flag = False
        self.sock = None

    def run(self):
        try:
            self.sock = socket.create_connection((self.host, 81), timeout=5)
            self.sock.sendall(b'GET /stream HTTP/1.1\r\nHost: ' + self.host.encode()
                              + b'\r\nConnection: close\r\n\r\n')
            buffer = b''
            while not self.stop_flag:
                chunk = self.sock.recv(65536)
                if not chunk:
                    break
                buffer += chunk
                count = buffer.count(b'\xff\xd8')
                if count:
                    self.frames += count
                    buffer = buffer[-2:]
        except Exception as exc:      # noqa: BLE001 - the point is to report it
            self.error = str(exc)

    def stop(self):
        self.stop_flag = True
        try:
            if self.sock:
                self.sock.close()
        except OSError:
            pass


def record(kind, ok, note=''):
    RESULTS.append((kind, ok, note))
    print(f"{'  ok  ' if ok else 'FAIL  '} {kind} {note}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--host', default='arturion-x1-cam01.local')
    parser.add_argument('--seconds', type=int, default=60)
    args = parser.parse_args()
    host = args.host
    base = f'http://{host}'

    code, status, _ = get_json(base + '/status', 8)
    print(f"camera {status['fw']} at {status['ip']}, uptime {status['uptime']} s "
          f"(last reset: {status.get('reset', '?')}), size {status['size']}, "
          f"viewer {status['viewer']}")
    start_uptime = status['uptime']
    fw = status['fw']
    original_size = status['size']
    # The camera serves one stream viewer at a time and a browser panel is also a
    # viewer - it takes the port back every couple of seconds. If somebody was
    # already watching before this script started, the stream counters here describe
    # that fight, not the camera, so they are reported and not judged.
    busy_port = bool(status['viewer'])
    if busy_port:
        print('  another viewer is already on the stream port (a panel?) - '
              'the stream checks will be reported, not judged')

    stream = Stream(host, 'first')
    stream.start()
    deadline = time.time() + args.seconds
    iterations = 0
    worst = 0.0
    timeouts = 0
    captures = 0

    while time.time() < deadline:
        iterations += 1
        try:
            value = random.choice([-2, -1, 0, 1, 2])
            _, _, took = get_json(f'{base}/settings?brightness={value}', 8)
            worst = max(worst, took)

            if iterations % 3 == 0:
                size = random.choice([0, 1, 2])
                _, _, took = get_json(f'{base}/settings?size={size}', 12)
                worst = max(worst, took)

            if iterations % 2 == 0:
                _, body, took = get(f'{base}/preview', 10)
                worst = max(worst, took)
                if not body.startswith(b'\xff\xd8'):
                    record('preview', False, 'not a JPEG')

            if iterations % 7 == 0:
                _, body, took = get(f'{base}/capture', 25)
                worst = max(worst, took)
                captures += 1
                if not body.startswith(b'\xff\xd8'):
                    record('capture', False, 'not a JPEG')

            # A second viewer takes the stream and leaves again: the port has to
            # survive being handed over while the first socket is still open.
            if iterations % 11 == 0:
                intruder = Stream(host, 'intruder')
                intruder.start()
                time.sleep(1.5)
                intruder.stop()
                intruder.join(timeout=5)

        except (urllib.error.URLError, socket.timeout, TimeoutError, ValueError) as exc:
            timeouts += 1
            record('request', False, f'{type(exc).__name__}: {exc}')

    print(f'\n{iterations} rounds, {captures} stills, worst request {worst * 1000:.0f} ms, '
          f'{timeouts} timeouts')
    first_frames = stream.frames
    stream.stop()
    stream.join(timeout=5)
    print(f'stream on port 81 delivered {first_frames} frames')

    # The camera has to still be the same camera afterwards.
    code, status_after, _ = get_json(base + '/status', 8)
    uptime_after = status_after['uptime']
    record('no reboot', uptime_after > start_uptime and status_after['fw'] == fw,
           f"uptime {start_uptime} -> {uptime_after} s, fw {status_after['fw']}")
    record('no deadlock', timeouts == 0, f'{timeouts} requests timed out')
    if busy_port or status_after['viewer']:
        print(f"  --   stream alive: {first_frames} frames - not judged, somebody else "
              f"holds the port (the camera serves one viewer at a time)")
    else:
        record('stream alive', first_frames > 10, f'{first_frames} frames')

    # And it must be able to serve a fresh viewer afterwards.
    fresh = Stream(host, 'after')
    fresh.start()
    time.sleep(3)
    fresh.stop()
    fresh.join(timeout=5)
    if busy_port or status_after['viewer']:
        print(f"  --   stream after the storm: {fresh.frames} frames in 3 s - not judged")
    else:
        record('stream after the storm', fresh.frames > 5, f'{fresh.frames} frames in 3 s')

    get_json(f'{base}/settings?size={original_size}', 12)

    failures = [r for r in RESULTS if not r[1]]
    print('\nPASS' if not failures else f'\nFAILED ({len(failures)})')
    return 0 if not failures else 1


if __name__ == '__main__':
    raise SystemExit(main())
