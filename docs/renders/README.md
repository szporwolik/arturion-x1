# CAD renders

3840 × 2160 renders of the key ARTURION-X1 mechanical parts, in the orientation
in which they mount on the rover. Geometry comes from the OpenSCAD sources in
[`mechanical/openscad`](../../mechanical/openscad); these PNGs are generated
artefacts, like STL exports.

| Render | Source model | Shows |
|---|---|---|
| [`drive-rear-wheel.png`](drive-rear-wheel.png) | [`drive-assembly.scad`](../../mechanical/openscad/drive-assembly.scad) | Rear driven wheel: 72T/18T 4:1 gear pair, N20 motor and mount, bearing housing, TPU-shod wheel |
| [`drive-front-wheel.png`](drive-front-wheel.png) | [`drive-assembly.scad`](../../mechanical/openscad/drive-assembly.scad) | Front undriven wheel: single 6002 bearing mount, axle, washer and M3 screw |
| [`enclosure-main.png`](enclosure-main.png) | [`enclosures.scad`](../../mechanical/openscad/enclosures.scad) | Main controller enclosure open at the front: frame, ESP32, power carrier and second-floor battery board |
| [`panel-front-sonar-led.png`](panel-front-sonar-led.png) | [`accessories.scad`](../../mechanical/openscad/accessories.scad) | Front panel housing with HC-SR04 sonar cutouts, sonar transducers and five headlight LEDs |
| [`panel-rear-led.png`](panel-rear-led.png) | [`accessories.scad`](../../mechanical/openscad/accessories.scad) | Rear panel housing with four red tail LEDs and the ARTURION-X1 registration plate |
| [`nerf-dart-holder.png`](nerf-dart-holder.png) | [`accessories.scad`](../../mechanical/openscad/accessories.scad) | Three-slot Nerf dart holder |
| [`cargo-basket.png`](cargo-basket.png) | [`accessories.scad`](../../mechanical/openscad/accessories.scad) | General cargo basket with the engraved motto |
| [`servo-connector-box.png`](servo-connector-box.png) | [`enclosures.scad`](../../mechanical/openscad/enclosures.scad) | Small servo connector box: housing, connector PCB with 8 illustrative 3-pin servo headers, mounting ears and lid |

## Rendering again

The scene wrappers and colour palette are in [`src/`](src), and
[`src/render.py`](src/render.py) drives OpenSCAD and composites the final images:

```powershell
python docs/renders/src/render.py            # 3840 × 2160 into docs/renders
python docs/renders/src/render.py --preview  # 1280 × 720 for framing checks
```

Requirements: OpenSCAD 2021 or newer, Python 3 with Pillow and NumPy.

Each scene is rendered on pure white and pure black backgrounds with identical
colours; the pair gives an exact alpha matte for the gradient backdrop and glow.
The `src/` wrappers include `use <...>` for the CAD modules and mirror only the
derived parameter values they need, because OpenSCAD's `use` does not export
top-level variables. Keep those mirrored values in sync if a CAD file's
parameters change. Illustrative hardware (LED lenses, sonar cans, the N20 motor
body, the TPU sleeve on the front wheel, the coloured plate layers and the
servo header pins) is drawn from dimensions already defined in the CAD files;
no geometry is edited in `mechanical/`.
