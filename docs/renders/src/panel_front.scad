// Front panel housing with sonar and headlights installed, standing upright.
use <../../../mechanical/openscad/accessories.scad>
include <palette.scad>
include <accessories_params.scad>

$fn = 96;

module led_5mm() {
    // Local -Z is out of the panel face.
    translate([0, 0, -1.0]) sphere(d = 5.0);
    translate([0, 0, -0.01]) cylinder(d = led_flange_d, h = 1.1);
    translate([0, 0, 1.0]) cylinder(d = 5.0, h = 3.0);
}

module sonar_module() {
    color(c_sonar_pcb)
        translate([-sonar_board_w / 2, sonar_y - sonar_board_h / 2,
                   panel_t + sonar_standoff])
            cube([sonar_board_w, sonar_board_h, sonar_board_t]);
    for (s = [-1, 1])
        translate([s * sonar_can_pitch / 2, sonar_y, 0]) {
            color(c_sonar)
                translate([0, 0, -6.5])
                    cylinder(d = sonar_can_d - 1.0, h = panel_t + sonar_standoff + 6.5);
            color(c_sonar_mesh)
                translate([0, 0, -6.85]) cylinder(d = 14.0, h = 0.4);
        }
    // Header pins and a small crystal on the rear of the HC-SR04 board.
    color(c_plastic)
        translate([-sonar_board_w / 2 + 4, sonar_y - 4, panel_t + sonar_standoff + sonar_board_t])
            cube([sonar_board_w - 8, 8, 4]);
    color(c_metal)
        translate([-2, sonar_y + 3, panel_t + sonar_standoff + sonar_board_t])
            cube([5, 3, 2]);
}

rotate([90, 0, 0]) {
    color(c_panel) front_body();
    color(c_cover) cover_blank();
    sonar_module();
    color(c_led_front) front_led_axes() led_5mm();
}
