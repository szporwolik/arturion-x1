// Small servo connector box: housing, connector PCB inside, and its lid beside it.
use <../../../mechanical/openscad/enclosures.scad>
include <palette.scad>

// Values mirrored from enclosures.scad V10.5 (see drive_params note).
pcb_l = 80;
pcb_w = 20;
pcb_t = 1.6;
under_pcb = 6;
inner_h = 35;
floor_t = 2.4;
lid_t = 2.4;
H = floor_t + inner_h;
W_outer = 36.8;
mount_ear_offset = 9;
mount_ear_r = 6;

$fn = 96;

module servo_connectors() {
    // Illustrative 3-pin servo headers on the connector board.
    n = 8;
    pitch = 9.2;
    for (i = [0:n - 1]) {
        x = (i - (n - 1) / 2) * pitch;
        color(c_plastic)
            translate([x, -3.9, floor_t + under_pcb + pcb_t])
                cube([6.8, 7.8, 8.6]);
        for (y = [-2.54, 0, 2.54])
            color(c_pinion)
                translate([x, y, floor_t + under_pcb + pcb_t + 8.6])
                    cube([0.64, 0.64, 2.2]);
    }
}

color(c_body) servo_box();
color(c_pcb) translate([-pcb_l / 2, -pcb_w / 2, floor_t + under_pcb])
    cube([pcb_l, pcb_w, pcb_t]);
servo_connectors();

// Lid laid flat beside the housing, same print orientation as the STL.
color(c_accent)
    translate([0, W_outer / 2 + mount_ear_offset + mount_ear_r + 24, 0])
        servo_lid();
