// Main controller enclosure, open at the front to show the electronics bay.
use <../../../mechanical/openscad/enclosures.scad>
include <palette.scad>

// Values mirrored from enclosures.scad V10.5 (see drive_params note).
main_pcb_l = 150;
main_pcb_t = 1.6;
main_pcb_h = 90;
main_foot_t = 4;
main_bottom_space = 7;
main_esp_top_below_screw = 6;
main_pcb_hole_inset_z = 4;
MZ = main_foot_t + main_bottom_space;
ESP_TOP = MZ + main_pcb_h - main_pcb_hole_inset_z - main_esp_top_below_screw;
power_x = -36;
power_y = 40;
power_carrier_t = 3.5;
power_under_pcb = 6;
power_z = 37;
power_pcb_l = 70;
power_pcb_t = 1.6;
power_pcb_h = 50;
PZB = power_z - power_pcb_h / 2;
PBOARDY = power_y + power_carrier_t + power_under_pcb;
ML = 176;
main_antenna_x_inset = 34;
main_antenna_y = 14;
MH = 111;

$fn = 96;

color(c_body) main_frame_upright();
color(c_pcb) translate([-main_pcb_l / 2, 0, MZ]) cube([main_pcb_l, main_pcb_t, main_pcb_h]);
color(c_esp) translate([-main_pcb_l / 2, main_pcb_t + 9, ESP_TOP - 28]) cube([55, 5, 28]);
color(c_power) power_installed();
color(c_battery)
    translate([power_x - power_pcb_l / 2, PBOARDY, PZB])
        cube([power_pcb_l, power_pcb_t, power_pcb_h]);
color(c_pinion) translate([-ML / 2 + main_antenna_x_inset, main_antenna_y, MH])
    cylinder(d = 6, h = 9);
