"""Does a photo quietly change the picture?

Finding 4 in docs/review-2026-12-07.md: every driver rebuild re-applied a
hard-coded saturation for this sensor, and the exposure half of a preset (gain
ceiling, AE level, AEC2) lived only in the sensor, so it was lost the moment the
driver was rebuilt. A still rebuilds the camera twice, so pressing "snapshot"
could change what the next frame looked like while the panel still said the same
preset name.

Measuring it is fiddlier than it sounds, because the sensor's own auto-exposure
drifts for a second or two after any change and a little all the time. So the
script measures everything the same way - settle, throw one frame away, average
three - and compares three pairs:

  control     nothing happens in between: the drift of the room and of the AE,
              which is this test's noise floor;
  still       either side of /capture (two driver rebuilds);
  size        either side of a resolution change (one rebuild).

A change is only reported as a loss of the picture when it is bigger than the
control drift.

    python cam-settings.py --host arturion-x1-cam01.local
"""

import argparse
import io
import json
import time
import urllib.request

from PIL import Image, ImageStat


def get(url, timeout):
    with urllib.request.urlopen(url, timeout=timeout) as response:
        return response.read()


def settings(base, query=''):
    return json.loads(get(base + '/settings' + query, 15).decode('utf-8'))


def one_frame(base):
    image = Image.open(io.BytesIO(get(base + '/preview', 15))).convert('RGB')
    return (ImageStat.Stat(image.convert('L')).mean[0],
            ImageStat.Stat(image.convert('HSV').getchannel('S')).mean[0],
            image.size)


def measure(base, settle=3.0, frames=3):
    """Settle, throw one frame away, then average the next few."""
    time.sleep(settle)
    one_frame(base)
    luma = chroma = 0.0
    size = None
    for _ in range(frames):
        l, c, size = one_frame(base)
        luma += l
        chroma += c
        time.sleep(0.2)
    return {'luma': luma / frames, 'chroma': chroma / frames, 'size': size}


def uptime(base):
    """The camera's own uptime, so a reboot cannot be mistaken for a bad setting."""
    try:
        return json.loads(get(base + '/status', 8).decode('utf-8'))['uptime']
    except Exception:      # noqa: BLE001 - a reboot is exactly what this reports
        return 'unreachable'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--host', default='arturion-x1-cam01.local')
    parser.add_argument('--slack', type=float, default=8.0,
                        help='percent above the control drift that still counts as the same picture')
    args = parser.parse_args()
    base = f'http://{args.host}'

    status = json.loads(get(base + '/status', 10).decode('utf-8'))
    original_size = status['size']
    print(f"camera {status['fw']}, size {original_size} "
          f"(last reset: {status.get('reset', '?')})")

    # Every measurement has to happen at the same resolution: a sensor readout mode
    # (binned VGA against QVGA, say) has its own noise and colour behaviour, and
    # comparing across modes would measure the mode, not the settings. So the test
    # moves the camera to one size first and comes back to it.
    working_size = 1
    settings(base, f'?size={working_size}')

    # A preset first (that is what fills the exposure fields), then one hand
    # change: exactly the picture an operator would have set up.
    print(f'\npreset sunny at size {working_size}, then saturation +2 by hand')
    settings(base, '?preset=sunny')
    manual = settings(base, '?saturation=2')
    print(f"  camera reports preset {manual['preset']!r}, saturation {manual['saturation']}")

    reference = measure(base)
    print(f"  reference            luma {reference['luma']:6.1f}  chroma {reference['chroma']:6.1f}"
          f"   (uptime {uptime(base)} s)")
    if reference['luma'] < 8.0:
        # At this light level the picture is gain and noise, and the auto-exposure
        # wanders far enough between two readings to drown any real change. Saying so
        # is better than reporting a number that means nothing.
        print('\nSKIPPED: the scene is too dark (luma below 8) for a pixel comparison - '
              'run this with the room lit')
        settings(base, f'?size={original_size}')
        settings(base, '?preset=auto')
        return 0

    control = measure(base)
    print(f"  control (no change)  luma {control['luma']:6.1f}  chroma {control['chroma']:6.1f}"
          f"   (uptime {uptime(base)} s)")
    drift = max(abs(control['luma'] - reference['luma']) / max(1.0, reference['luma']),
                abs(control['chroma'] - reference['chroma']) / max(1.0, reference['chroma']))
    print(f"  drift of this test   {drift * 100:.1f} %")

    still = get(base + '/capture', 30)
    print(f"\n  took a still: {len(still)} bytes")
    after_still = measure(base)
    print(f"  after the still      luma {after_still['luma']:6.1f}  chroma {after_still['chroma']:6.1f}"
          f"   (uptime {uptime(base)} s)")

    settings(base, '?size=2')
    away = measure(base)
    print(f"  at another size      luma {away['luma']:6.1f}  chroma {away['chroma']:6.1f}"
          f"   (uptime {uptime(base)} s)")
    settings(base, f'?size={working_size}')
    after_size = measure(base)
    print(f"  back at size {working_size}      luma {after_size['luma']:6.1f}  chroma {after_size['chroma']:6.1f}"
          f"   (uptime {uptime(base)} s)")

    reported = settings(base)

    # What the old code did at every rebuild, measured on this camera: it forced
    # saturation to -2 for this sensor. Taking that value on purpose shows how big
    # the change was - it is the number the fix keeps out of the picture, not a
    # verdict on -2 being a good default at boot.
    settings(base, '?saturation=-2')
    forced = measure(base)
    print(f"  at saturation -2     luma {forced['luma']:6.1f}  chroma {forced['chroma']:6.1f}"
          f"   (uptime {uptime(base)} s)")
    forced_delta = abs(forced['chroma'] - reference['chroma']) / max(1.0, reference['chroma'])
    print(f"  that is what a rebuild used to cost: {forced_delta * 100:.1f} % of chroma")

    settings(base, f'?size={original_size}')
    settings(base, '?preset=auto')

    failures = 0

    def check(ok, what):
        nonlocal failures
        print(f"{'  ok  ' if ok else 'FAIL  '} {what}")
        if not ok:
            failures += 1

    def same(a, b, what):
        luma = abs(a['luma'] - b['luma']) / max(1.0, b['luma'])
        chroma = abs(a['chroma'] - b['chroma']) / max(1.0, b['chroma'])
        allowed = drift + args.slack / 100.0
        check(luma <= allowed and chroma <= allowed,
              f"{what}: luma {luma * 100:.1f} %, chroma {chroma * 100:.1f} % "
              f"(allowed {allowed * 100:.1f} %)")

    print('')
    check(reported['saturation'] == 2, 'the hand-set saturation is still reported as 2')
    same(after_still, reference, 'a still kept the picture')
    same(after_size, reference, 'a size round trip kept the picture')

    print('\nPASS' if failures == 0 else f'\nFAILED ({failures})')
    return 0 if failures == 0 else 1


if __name__ == '__main__':
    raise SystemExit(main())
