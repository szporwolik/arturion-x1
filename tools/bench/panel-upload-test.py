"""Can a bad panel upload take the interface away?

Finding 3 in docs/review-2026-12-07.md: POST /api/panel counted bytes *written*, so
a short write shrank the file and the expectation together and the completeness
check passed; and the running panel was deleted before the new one was renamed into
place, so a failed rename left the rover with no interface at all.

Four uploads are tried, and after every one of them the panel is fetched again:

  wrong password   must be refused without touching the disk
  not gzip         a body that is not a gzip member must be refused
  truncated        fewer bytes than Content-Length promised must be refused
  the real thing   the bundle this repository builds must be accepted and served

The last one restarts the rover, which is what publishing a panel does. The
filesystem semantics behind the swap (rename does not overwrite, so the old file is
moved aside first) are asserted by the code and can only be exercised on the board;
this script proves the four outcomes the operator can cause.

    python panel-upload-test.py --host arturion-x1.local --password ... --bundle firmware/core/data/index.html.gz
"""

import argparse
import gzip
import time
import urllib.error
import urllib.request


def panel(base, timeout=10):
    """What a browser does: ask for the panel, accept gzip."""
    request = urllib.request.Request(base + '/', headers={'Accept-Encoding': 'gzip'})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            return response.status, len(response.read()), response.headers.get('Content-Encoding')
    except urllib.error.HTTPError as exc:
        return exc.code, 0, None
    except Exception as exc:      # noqa: BLE001 - a dead rover is an answer
        return 0, 0, str(exc)


def upload(base, password, body, declared=None, timeout=25):
    headers = {
        'Content-Type': 'application/octet-stream',
        'X-Ota-Password': password,
        'Content-Length': str(len(body) if declared is None else declared),
    }
    request = urllib.request.Request(base + '/api/panel', data=body, headers=headers,
                                     method='POST')
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            return response.status, response.read().decode('utf-8', 'replace')
    except urllib.error.HTTPError as exc:
        return exc.code, exc.read().decode('utf-8', 'replace')
    except Exception as exc:      # noqa: BLE001
        return 0, str(exc)


def wait_online(base, seconds=45):
    deadline = time.time() + seconds
    while time.time() < deadline:
        code, size, encoding = panel(base, timeout=5)
        if code == 200 and encoding == 'gzip' and size > 1000:
            return True
        time.sleep(1)
    return False


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--host', default='arturion-x1.local')
    parser.add_argument('--password', required=True)
    parser.add_argument('--bundle', default='firmware/core/data/index.html.gz')
    args = parser.parse_args()
    base = f'http://{args.host}'

    with open(args.bundle, 'rb') as handle:
        bundle = handle.read()
    print(f"bundle {args.bundle}: {len(bundle)} bytes, gzip {'yes' if bundle[:2] == b'\x1f\x8b' else 'NO'}")

    code, size, encoding = panel(base)
    print(f"panel before: HTTP {code}, {size} bytes, encoding {encoding}")
    assert code == 200 and encoding == 'gzip', 'the panel must be served before the test'

    results = []

    def record(name, ok, note):
        results.append((name, ok, note))
        print(f"{'  ok  ' if ok else 'FAIL  '} {name}: {note}")

    # 1. wrong password: refused, nothing written.
    code, body = upload(base, 'not-the-password', b'\x1f\x8b\x08' + b'\x00' * 20000)
    still = panel(base)
    record('wrong password', code in (403, 400) and still[0] == 200,
           f"HTTP {code} {body.strip()[:80]}, panel still HTTP {still[0]}")

    # 2. a body that is not a gzip member.
    payload = b'NOTGZIP!' * 4000
    code, body = upload(base, args.password, payload)
    still = panel(base)
    record('not gzip', code == 400 and still[0] == 200,
           f"HTTP {code} {body.strip()[:80]}, panel still HTTP {still[0]}")

    # 3. fewer bytes than promised: the connection ends mid-body.
    shortened = bundle[: max(4096, len(bundle) // 3)]
    code, body = upload(base, args.password, shortened, declared=len(bundle))
    still = panel(base)
    record('truncated', code in (400, 403, 0) and still[0] == 200,
           f"HTTP {code} {body.strip()[:80]}, panel still HTTP {still[0]}")

    # 4. the real bundle: accepted, then served after the restart.
    before = gzip.decompress(bundle)[:60].decode('utf-8', 'replace')
    code, body = upload(base, args.password, bundle)
    online = wait_online(base)
    served = panel(base)
    same = False
    if served[0] == 200:
        request = urllib.request.Request(base + '/', headers={'Accept-Encoding': 'gzip'})
        with urllib.request.urlopen(request, timeout=10) as response:
            same = gzip.decompress(response.read())[:60].decode('utf-8', 'replace') == before
    record('the real bundle', code == 200 and online and same,
           f"HTTP {code} {body.strip()[:60]}, served again: {online}, identical: {same}")

    failures = [r for r in results if not r[1]]
    print('\nPASS' if not failures else f'\nFAILED ({len(failures)})')
    return 0 if not failures else 1


if __name__ == '__main__':
    raise SystemExit(main())
