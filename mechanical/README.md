# Mechanical design

Four parametric OpenSCAD files, one job each. Units are millimetres throughout;
OpenSCAD 2021 or later opens all of them. Every file carries its own revision in
its first line (*ARTURION-X1 DRIVE V4.9*, *ACCESSORIES V8.2*, the enclosure
library *V10.5*, *ARTURION NAVCAM V7*), because a file name with a number in it
starts lying the first time somebody forgets to rename it - git is the history.

| File | What it holds |
|---|---|
| [`openscad/drive-assembly.scad`](openscad/drive-assembly.scad) | everything that touches a wheel: driven and undriven axles, bearing housings, the 4:1 gear pair, N20 mounts and the wheels |
| [`openscad/enclosures.scad`](openscad/enclosures.scad) | the electronics housings: the main controller body with its lid, feet and cable slots, the second-floor power carrier, the front and rear panels, and the servo box |
| [`openscad/accessories.scad`](openscad/accessories.scad) | the closed front and rear panels (sonar opening, light plates in four colours) and their layout views |
| [`openscad/navcam-01-assembly.scad`](openscad/navcam-01-assembly.scad) | the camera mast: base, pan mount, pan/tilt head, camera hook, translucent beacon cap, and the deck it all stands on |

Each file selects one part with `part` in the customizer: `layout` or `assembly`
for a view of the whole thing, or a single printable piece. The selector list at
the top of each file is the complete list of what can be exported, and opening a
file with the default selection shows the whole assembly rather than nothing.

The parameter blocks are not consistently spaced (`name = value` in some files,
`name=value` in others) because the OpenSCAD customizer rewrites that block in its
own style whenever somebody saves the file from it. Re-spacing the block by hand
lasts until the next save, so it is not worth a formatting pass.

## The drive

Reduction is 18:72 = **4:1**, module 1, so the centre distance is 45 mm and the
large gear is 74 mm across - the assertion `axle_drop - large_OD/2 >= 3` is what
keeps it clear of the chassis.

| Part (`part=`) | What it is |
|---|---|
| `shaft` | driven axle: 16 mm hex wheel interface, two 6002 journals, transverse M3 retainer, 10 mm D-shaft with a flat for the large gear |
| `bearing_mount`, `bearing_cap` | housing that carries both 6002-2RS bearings, and its 3 mm cover on a 39 mm screw pitch |
| `inner_spacer`, `retainer_spacer` | axial spacers around the bearing pair |
| `gear_large`, `gear_motor` | 72-tooth driven gear, 18-tooth N20 pinion with an M2 radial grub screw (not M3) |
| `drive_spacer` | fills the spare D-shaft until a belt pulley exists |
| `motor_mount`, `motor_clamp` | N20 cradle with a slot for mesh adjustment, two M3 screws and side-loading nut pockets |
| `wheel` | parametric disc: continuous rim, six radial spokes, 16 mm hex socket, 25 mm wide |
| `bushing`, `bushing_test` | printed bushes that stand in for the 6002 bearings (15 to 32 mm) |
| `tire`, `tire_fit_test` | the removable TPU sleeve for the printed wheel: its pockets take the 36 lugs, `tire_fit_test` prints one short section at the real diameter so the fit is checked before the whole ring |
| `wheel_tpu_assembly` | wheel and tire together, for checking the lips, the interference and that the sleeve cannot walk off axially |
| `fit_test` | the same seat at three clearances, printed before anything else |
| `front_single_assembly`, `front_single_shaft`, `front_single_mount`, `front_single_retainer` | undriven front axle with **one** bearing and an axial M3 screw |
| `front_dual_assembly`, `front_dual_shaft` | undriven front axle reusing the rear two-bearing shaft without the gear and drive end |

## Parameters that must be measured, not assumed

The files assert rather than guess, but five numbers come from the real parts:

- `motor_w`, `motor_h`, `motor_len`, `gearbox_len`, `motor_shaft_len` - the N20 in
  hand, not the drawing. A pinion and its stop must fit inside `motor_shaft_len`.
- `wheel_d` - 125, 150 or 200 mm, whatever the plywood discs measure.
- `bearing_*`, `seat_clearance`, `shaft_clearance` - the 6002 bearings and the
  print. Print `fit_test` and `bushing_test` first: these are the only two
  dimensions where a tenth of a millimetre decides whether the axle turns or binds.
- `hex_af`, `wheel_hex_clearance` - the 16 mm hex on the wheel must be a push fit,
  not a hammer fit.
- `axle_drop` - how far the axle centre sits below the chassis underside, 40 mm
  now; it is also what has to clear the 74 mm gear.

The servo numbers in the mast and enclosure files are the other set to distrust:
`servo_pitch`, `servo_screw` and the horn dimensions are marked as assumed in the
files, and are replaced the day somebody measures an actual Miuzei servo and its
horn.

## Exporting

```text
OpenSCAD -> open the file -> choose `part` in the customizer -> F6 -> File > Export > STL
```

Every part is already oriented for printing. PETG for the loaded brackets
(`bearing_mount`, `motor_mount`, wheel), PLA is fine for the `fit_test` coupons.

A changed dimension is not a finished change until the part has been printed,
fitted and written down: these files are geometry, and geometry that has never
been held in the hand is still a hypothesis. Where a measurement replaced an
assumed number, the comment beside that number says so.

## Folders

- `openscad/` - parametric sources, the only place geometry is edited.
- `stl/` - exported meshes, one file per part, named after the `part` selector.
  Empty in git on purpose: an export is a build artefact, regenerated from the
  source and never edited.
- `3mf/` - slicer projects when a part needs specific settings.

## Provenance and licences

All four files are our own work under MIT, with one exception: the `camera_hook`
module in `openscad/navcam-01-assembly.scad` is a fork derived from the hinge STL
of the *XIAO Sense Case (Seeed Studio ESP32S3 Sense) with Bracket* by Greg Thomas
([Printables model 905838](https://www.printables.com/model/905838-xiao-sense-case-seeed-studio-esp32s3-sense-with-br),
CC BY-NC 4.0) and stays under the same attribution and non-commercial terms.
The arm is not modelled here: it is the **EEZYbotARM MK1** by theGHIZmo
([Instructables](https://www.instructables.com/EEZYbotARM/),
[Thingiverse](https://www.thingiverse.com/thing:1015238)), printed 1:1 as
published and licensed CC BY-NC-SA 4.0. Full terms: [THIRD-PARTY.md](../THIRD-PARTY.md).

## Related reading

- The spool-wheel idea that came before the plywood discs, and the measurements
  that decided it: [docs/engineering-notes.md](../docs/engineering-notes.md).
- What the drive actually draws and delivers on the bench:
  [docs/bench-tests.md](../docs/bench-tests.md).
- The arm's measured workspace and the servo positions that came out of it:
  [docs/arm-calibration.md](../docs/arm-calibration.md).