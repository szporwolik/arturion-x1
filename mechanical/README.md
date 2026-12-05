# Mechanical design

One parametric OpenSCAD file holds the whole drive, and a second one holds the
camera mast:

**[`openscad/drive-assembly.scad`](openscad/drive-assembly.scad)** — the header
records the design revision (*ARTURION-X1 DRIVE V4.7*), units are millimetres,
OpenSCAD 2021 or later. The file name carries no version on purpose: git is the
version history, and a name with a number in it starts lying the first time
somebody forgets to rename it. It replaces the earlier
`wheel-hub-and-half-shaft.scad`, which modelled only the hub and the shaft; that
file and its STL are gone.

**[`openscad/navcam-01-assembply.scad`](openscad/navcam-01-assembply.scad)** — the
camera mast: the printed case (a Printables model, linked and not copied), the
400 × 300 × 6 mm plywood deck it all stands on, and a list of the mast dimensions
that are still unmeasured. Only the deck is a solid today; the mast appears when
`mast_h` and `mast_d` are set from a real measurement, so the file cannot quietly
grow a made-up height.

## What is in it

Everything that touches a wheel, one printed part each unless noted:

| part (`part=` selector) | what it is |
|---|---|
| `assembly` | the whole rear axle with motor, gears and wheel, for checking clearances |
| `shaft` | driven axle: 16 mm hex wheel interface, two 6002 journals, transverse M3 retainer, 10 mm D-shaft with 1.5 mm flat for the large gear |
| `bearing_mount` | housing that carries both 6002-2RS bearings |
| `bearing_cap` | 3 mm cover, two M3 screws on a 39 mm pitch |
| `inner_spacer`, `retainer_spacer` | axial spacers around the bearing pair |
| `gear_large` | 72 teeth, module 1, on the driven shaft |
| `gear_motor` | 18 teeth pinion on the N20 shaft, M2 radial grub screw (not M3) |
| `drive_spacer` | fills the 36 mm of spare D-shaft until a belt pulley exists |
| `motor_mount`, `motor_clamp` | N20 cradle with a slot for mesh adjustment, two M3 screws and side-loading nut pockets |
| `wheel` | parametric disc: continuous rim, six radial spokes, 16 mm hex socket, 25 mm wide |
| `bushing`, `bushing_test` | printed bushes that stand in for the 6002 bearings (15 → 32 mm) |
| `fit_test` | the same seat at three clearances, printed before anything else |
| `front_single_assembly`, `front_single_shaft`, `front_single_mount`, `front_single_retainer` | undriven front axle with **one** bearing and an axial M3 screw |
| `front_dual_assembly`, `front_dual_shaft` | undriven front axle reusing the rear two-bearing shaft without the gear and drive end |

Reduction is 18:72 = **4:1**, module 1, so the centre distance is 45 mm and the
large gear is 74 mm across — the assertion `axle_drop − large_OD/2 >= 3` is what
keeps it clear of the chassis.

## Parameters that must be measured, not assumed

The file asserts rather than guesses, but five numbers come from the real parts:

- `motor_w`, `motor_h`, `motor_len`, `gearbox_len`, `motor_shaft_len` — the N20 in
  hand, not the drawing. A pinion and its stop must fit inside `motor_shaft_len`.
- `wheel_d` — 125, 150 or 200 mm, whatever the plywood discs measure.
- `bearing_*`, `seat_clearance`, `shaft_clearance` — the 6002 bearings and the
  print. Print `fit_test` and `bushing_test` first: these are the only two
  dimensions where a tenth of a millimetre decides whether the axle turns or binds.
- `hex_af`, `wheel_hex_clearance` — the 16 mm hex on the wheel must be a push fit,
  not a hammer fit.
- `axle_drop` — how far the axle centre sits below the chassis underside, 40 mm
  now; it is also what has to clear the 74 mm gear.

## Exporting

```text
OpenSCAD → open the file → choose `part` in the customizer → F6 → File ▸ Export ▸ STL
```

Every part is already oriented for printing. PETG for the loaded brackets
(`bearing_mount`, `motor_mount`, wheel), PLA is fine for the `fit_test` coupons.

## Folders

- `openscad/` — parametric sources, the only place geometry is edited.
- `stl/` — exported meshes, one file per part, named after the `part` selector.
  Currently empty: nothing has been exported yet.
- `3mf/` — slicer projects when a part needs specific settings.

## Status

The file is a design, not a validated assembly. Nothing from it has been printed
and measured yet, and the drive on the bench still runs the earlier, simpler
mounting. Treat every dimension above as a hypothesis until the first coupon says
otherwise, and record what changed here when it does.
