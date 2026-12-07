"""Does one slow viewer block everybody else?

Finding 4 in docs/review-2026-12-07.md: the stream held the sensor mutex for the
whole socket write of a frame, so a viewer that read slowly (or stopped reading)
kept /settings, /preview and /capture waiting for as long as the socket took -
seconds per frame. The frame is copied out of the driver into a PSRAM buffer now,
and the mutex is released before the write.

Three viewers are tested in turn, each while the rest of the camera is asked to do
its normal work:

  fast    reads everything: the reference
  slow    reads one kilobyte every 300 ms
  stalled reads two frames and then stops, keeping the socket open

For each, the script measures how long /status, /settings and /capture take and
whether the settings really applied (`applied` in the answer). A stalled viewer is
also the case where the old code had no way to answer until the write timed out.

    python cam-slow-viewer.py --host arturion-x1-cam01.local
"""

import argparse
import json
import socket
import threading
import time
import urllib.request


def get(url, timeout):
    started = time.time()
    with urllib.request.urlopen(url, timeout=timeout) as response:
        body = response.read()
    return body, (time.time() - started) * 1000.0


def get_json(url, timeout):
    body, ms = get(url, timeout)
    return json.loads(body.decode('utf-8')), ms


class Viewer(threading.Thread):
    """A stream client with a policy for how fast it reads."""

    def __init__(self, host, mode):
        super().__init__(daemon=True)
        self.host = host
        self.mode = mode
        self.frames = 0
        self.bytes = 0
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
                self.bytes += len(chunk)
                count = buffer.count(b'\xff\xd8')
                self.frames += count
                buffer = buffer[-2:]
                if self.mode == 'slow':
                    time.sleep(0.3)
                elif self.mode == 'stalled' and self.frames >= 2:
                    # Two frames is enough to prove it is being served; from here it
                    # reads nothing and does not close.
                    while not self.stop_flag:
                        time.sleep(0.2)
        except Exception as exc:      # noqa: BLE001 - a dropped socket is the answer
            self.error = str(exc)

    def stop(self):
        self.stop_flag = True
        try:
            if self.sock:
                self.sock.close()
        except OSError:
            pass


def probe(base, label, results):
    status, ms_status = get_json(base + '/status', 15)
    settings, ms_settings = get_json(base + '/settings?brightness=1', 15)
    still, ms_capture = get(base + '/capture', 30)
    print(f"  {label:<9} /status {ms_status:6.0f} ms   /settings {ms_settings:6.0f} ms "
          f"(applied {settings.get('applied')})   /capture {ms_capture:6.0f} ms "
          f"({len(still)} B)")
    results.append({
        'label': label,
        'status': ms_status,
        'settings': ms_settings,
        'capture': ms_capture,
        'applied': settings.get('applied'),
        'still_ok': still.startswith(b'\xff\xd8'),
    })


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--host', default='arturion-x1-cam01.local')
    parser.add_argument('--settle', type=float, default=2.0)
    parser.add_argument('--budget', type=float, default=6000.0,
                        help='what counts as "the camera answered in time", in ms')
    args = parser.parse_args()
    base = f'http://{args.host}'

    status = json.loads(get(base + '/status', 10)[0].decode('utf-8'))
    print(f"camera {status['fw']}, uptime {status['uptime']} s "
          f"(last reset: {status.get('reset', '?')})")

    results = []
    for mode in ('fast', 'slow', 'stalled'):
        viewer = Viewer(args.host, mode)
        viewer.start()
        time.sleep(args.settle)
        print(f"\nviewer: {mode} ({viewer.frames} frames, {viewer.bytes} bytes so far)")
        probe(base, mode, results)
        if mode == 'stalled':
            # While it is still holding the port open, ask the camera for everything
            # the panel needs: this is the interesting case.
            print('  (still stalled)')
            probe(base, 'stalled2', results)
        viewer.stop()
        viewer.join(timeout=5)
        time.sleep(0.5)

    # A freed port must serve a new viewer.
    fresh = Viewer(args.host, 'fast')
    fresh.start()
    time.sleep(3)
    fresh.stop()
    fresh.join(timeout=5)
    print(f"\nafter the stalled viewer closed: {fresh.frames} frames in 3 s")

    failures = 0

    def check(ok, what):
        nonlocal failures
        print(f"{'  ok  ' if ok else 'FAIL  '} {what}")
        if not ok:
            failures += 1

    print('')
    for row in results:
        check(row['status'] <= args.budget and row['settings'] <= args.budget
              and row['capture'] <= args.budget,
              f"{row['label']}: every request answered within {args.budget:.0f} ms")
        check(row['applied'] is True and row['still_ok'],
              f"{row['label']}: the setting was applied and a still came back")
    check(fresh.frames > 5, 'a new viewer is served after the stalled one left')

    print('\nPASS' if failures == 0 else f'\nFAILED ({failures})')
    return 0 if failures == 0 else 1


if __name__ == '__main__':
    raise SystemExit(main())
