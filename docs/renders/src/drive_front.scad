// Front undriven wheel: single bearing, axle and the same TPU-shod wheel.
use <../../../mechanical/openscad/drive-assembly.scad>
include <palette.scad>
include <drive_params.scad>

$fn = 96;

rotate([90, 0, 0]) {
    color(c_tire) translate([0, 0, -tire_lip_axial - tire_width_clearance / 2]) tire();
    color(c_wheel) wheel();

    color(c_metal) front_single_shaft();
    color(c_body) translate([0, 0, bearing_z]) front_single_mount();
    for (z = [bearing_z - cap_h, front_single_rear_face])
        color(c_accent) translate([0, 0, z]) bearing_cap();
    color(c_metal_dark) translate([0, 0, bearing_z])
        if (use_bushings) bushing(); else bearing_reference();
    color(c_spacer) translate([0, 0, front_single_rear_face]) front_single_retainer();

    // Illustrative washer and M3 screw from the CAD reference phantoms
    color(c_metal) translate([0, 0, front_single_shaft_len])
        difference() {
            cylinder(d = front_single_washer_od, h = front_single_washer_h);
            translate([0, 0, -0.1]) cylinder(d = 3.2, h = front_single_washer_h + 0.2);
        }
    color(c_metal_dark) translate([0, 0, front_single_shaft_len + front_single_washer_h])
        cylinder(d = 5.8, h = 3);
}
