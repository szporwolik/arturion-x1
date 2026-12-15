// Rear panel housing with tail lights and the ARTURION-X1 registration plate.
use <../../../mechanical/openscad/accessories.scad>
include <palette.scad>
include <accessories_params.scad>

$fn = 96;

module led_5mm() {
    translate([0, 0, -1.0]) sphere(d = 5.0);
    translate([0, 0, -0.01]) cylinder(d = led_flange_d, h = 1.1);
    translate([0, 0, 1.0]) cylinder(d = 5.0, h = 3.0);
}

rotate([90, 0, 0]) {
    color(c_panel) rear_body();
    color(c_cover) cover_blank();

    color(c_led_rear) {
        for (s = [-1, 1])
            translate([s * rear_led_first_x, led_y, 0]) led_5mm();
        rear_outer_led_axes() led_5mm();
    }

    // Registration plate seated in the rear pocket, colours as designed.
    translate([0, plate_y, plate_pocket_t]) rotate([0, 180, 0]) {
        color(c_plate_white) plate_white();
        color(c_plate_black) plate_black();
        color(c_plate_blue) plate_blue();
        color(c_plate_red) plate_red();
    }
}
