// Rear driven wheel: gear pair, N20 motor, bearing housing and TPU-shod wheel.
// Shown in the mounted orientation used on the rover (model Y = up, Z = axle).
use <../../../mechanical/openscad/drive-assembly.scad>
include <palette.scad>
include <drive_params.scad>

$fn = 96;

function pinion_height_gap() = motor_face_z - drive_z - pinion_h;

rotate([90, 0, 0]) {
    // Wheel and TPU sleeve
    color(c_tire) translate([0, 0, -tire_lip_axial - tire_width_clearance / 2]) tire();
    color(c_wheel) wheel();

    // Axle, bearings, spacers
    color(c_metal) shaft(true);
    color(c_body) translate([0, 0, bearing_z]) bearing_mount();
    for (z = [bearing_z - cap_h, rear_face])
        color(c_accent) translate([0, 0, z]) bearing_cap();
    for (z = [bearing_z, rear_face - bearing_w])
        color(c_metal_dark) translate([0, 0, z])
            if (use_bushings) bushing(); else bearing_reference();
    color(c_spacer) translate([0, 0, bearing_z + bearing_w]) ring_spacer(bearing_gap);
    color(c_spacer) translate([0, 0, rear_face]) ring_spacer(retainer_h);

    // Illustrative M3 transverse retainer, from the CAD reference phantom
    color(c_metal) translate([0, 0, pin_z]) rotate([0, 90, 0]) union() {
        cylinder(d = 3, h = journal_d + 5, center = true);
        translate([0, 0, -journal_d / 2 - 1.65]) cylinder(d = 5.7, h = 1.65);
        translate([0, 0, journal_d / 2]) cylinder(d = 5.5 / cos(30), h = 2.4, $fn = 6);
    }

    // 4:1 gear pair
    color(c_gear) translate([0, 0, drive_z]) gear_large();
    color(c_metal_dark) translate([0, 0, drive_z + large_hub_h]) drive_spacer();
    color(c_pinion) translate([center_dist, 0, drive_z]) rotate([0, 0, 180 / z_small]) gear_motor();

    // Motor cradle and N20 body (reference envelope from the same parameters)
    color(c_body) translate([center_dist, 0, motor_face_z]) motor_mount();
    color(c_accent) translate([center_dist, 0, motor_face_z]) motor_clamp();
    color(c_gearhead) translate([center_dist, 0, motor_face_z])
        linear_extrude(gearbox_len) n20_profile(0);
    color(c_motor) translate([center_dist, 0, motor_face_z + gearbox_len])
        linear_extrude(motor_len - gearbox_len) n20_profile(0);
    color(c_metal) translate([center_dist, 0, motor_face_z - pinion_height_gap()])
        cylinder(d = motor_shaft_d, h = pinion_height_gap() + 0.1);
    color(c_pinion) translate([center_dist - 4, 0, motor_face_z + motor_len])
        cube([2, 4, 2.5], center = false);
    color(c_pinion) translate([center_dist + 2, 0, motor_face_z + motor_len])
        cube([2, 4, 2.5], center = false);
}
