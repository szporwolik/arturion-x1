// ARTURION NAVCAM V7 - mm. No original Heavy Duty parts needed.
// Our own work under MIT, except camera_hook: a fork derived from the hinge STL of
// "XIAO Sense Case (Seeed Studio ESP32S3 Sense) with Bracket" by Greg Thomas
// (Printables model 905838, CC BY-NC 4.0), which stays under the same attribution
// and non-commercial terms. See THIRD-PARTY.md.
/* [Part] */
part = "layout"; // [layout,mast_base,pan_mount,pan_tilt,camera_hook,beacon_cap,horn_test,assembly]
/* [Mast] */
tube_d = 10; tube_clearance=.25; base_depth=40; head_depth=24;
base_t = 5; cable_chamber=7; cable_bore=8; cable_exit_w=8;
collar_d = 22; clamp_lug=18; clamp_screw_x=14.5;
lighten = true;
/* [Head wiring and status LED] */
head_plate_t = 8; cable_channel_d=5.5;
led_d = 5.2; led_flange_d=6.2; led_flange_depth=5.5; led_y=-20; led_boss_d=10; led_boss_h=8;
/* [Removable translucent beacon] */
cap_wall = .8; cap_clearance=.25; cap_height=16; cap_seat=3.5; cap_taper=5; led_wire_d=3.2;
/* [Servo - measure actual Miuzei before printing] */
servo_l = 22.6; servo_w=12.2; servo_clearance=.5;
servo_pitch = 28; // assumed mounting hole spacing
servo_screw = 2.2; servo_under_flange=16; // assumed
shaft_offset = 5.5; servo_above_flange=8; // assumed
/* [Double arm horn - measure actual horn] */
horn_length = 25; horn_width=7; horn_hub=9; horn_depth=2.2;
horn_clearance = .3; horn_screw=2.1; horn_inner=5; horn_outer=10.5;
/* [Camera fork - derived from original hinge STL] */
fork_gap = 6.4; fork_ear=5; fork_radius=3.55; fork_hole=3.5;
fork_offset = 23; fork_clearance=.35; layout_gap=12;
/* [Hidden] */
$fn=64; e=.05; horn_plate=5.5;

module plate(w,l,t,r=2) {linear_extrude(t)hull()for (x=[-w/2+r,w/2-r],y=[-l/2+r,l/2-r])translate([x,y])circle(r=r);}

module slot(a,b,d,h) {hull()for (x=[a,b])translate([x,0,0])cylinder(d=d,h=h);}
// Split collar: bolts squeeze the collar, never press directly on carbon.

module collar(h) {union() {cylinder(d=collar_d,h=h);translate([0,-7,0])cube([clamp_lug,14,h]);}}

module collar_cut(h) {translate([0,0,-e])cylinder(d=tube_d+tube_clearance,h=h+2*e);translate([0,-.8,-e])cube([clamp_lug+2,1.6,h+2*e]);for (z=[h*.28,h*.72])translate([clamp_screw_x,-9,z])rotate([-90,0,0])cylinder(d=3.4,h=18);}
// Tube rests on annular shoulder; cables may leave sideways or underneath.
// Side outlet is diagonal (-X,+Y), clear of mounting holes and ribs.

module mast_base() {seat=base_t+cable_chamber;
  difference() {union() {plate(70,70,base_t);translate([0,0,base_t-e])collar(cable_chamber+base_depth+e);
      for (a=[90,180,270])rotate([0,0,a])hull() {translate([9,-3,base_t-e])cube([22,6,2]);translate([9,-3,seat+17])cube([3,6,2]);}}
    translate([0,0,seat])collar_cut(base_depth);
    translate([0,0,-e])cylinder(d=cable_bore,h=seat+2*e);
    rotate([0,0,135])translate([0,-cable_exit_w/2,base_t-e])cube([25,cable_exit_w,cable_chamber]);
    for (x=[-27,27],y=[-27,27])translate([x,y,-e])cylinder(d=4.5,h=base_t+2*e);
}}
// Flange frame: servo inserted from top, body enters rectangular cavity.

module frame() {difference() {plate(36,24,4);translate([-servo_l/2-servo_clearance/2,-servo_w/2-servo_clearance/2,-e])cube([servo_l+servo_clearance,servo_w+servo_clearance,4+2*e]);for (x=[-servo_pitch/2,servo_pitch/2])translate([x,0,-e])cylinder(d=servo_screw,h=4+2*e);}}
// Raised flange frame with open sides for wiring and nuts. Axis at mast centre.

module pan_mount() {
  deck=head_depth+head_plate_t;
  difference() {union() {
      collar(head_depth+e);
      translate([0,0,head_depth])plate(40,26,head_plate_t);
      // Fixed LED pod, connected to deck by a short web; below rotating horn.
      hull() {translate([0,sign(led_y)*10,head_depth])cylinder(d=led_boss_d,h=led_boss_h);translate([0,led_y,head_depth])cylinder(d=led_boss_d,h=led_boss_h);}
      // Raised circular seat keeps the cap clear of the connecting web.
      translate([0,led_y,head_depth+led_boss_h-e])cylinder(d=led_boss_d,h=cap_seat+e);
      for (y=[-1,1])translate([-shaft_offset-18,y*10-2,deck-e])cube([36,4,servo_under_flange+2]);
      translate([-shaft_offset,0,deck+servo_under_flange+1.8])frame();
    }collar_cut(head_depth);
    // Mast bore joins radial tunnel, exiting toward +Y, away from LED.
    translate([0,0,head_depth-e])cylinder(d=cable_bore,h=head_plate_t+2*e);
    translate([0,0,head_depth+head_plate_t/2])rotate([-90,0,0])cylinder(d=cable_channel_d,h=18);
    // Separate LED wire branch from central bore into underside counterbore.
    translate([0,0,head_depth+2.5])rotate([90,0,0])cylinder(d=led_wire_d,h=abs(led_y));
    // LED inserted from underside; flange seats in counterbore.
    translate([0,led_y,head_depth-e])cylinder(d=led_d,h=led_boss_h+cap_seat+2*e);
    translate([0,led_y,head_depth-e])cylinder(d=led_flange_d,h=led_flange_depth+e);
    if (lighten)for (y=[-1,1])translate([-shaft_offset-11,y*10-3,deck+4])cube([22,6,10]);
}}
// Recess on underside; arm pockets and centre hub, with slots through remaining plate.

module horn_cuts(t=horn_plate) {translate([0,0,-e]) {slot(-horn_length/2+horn_width/2,horn_length/2-horn_width/2,horn_width+horn_clearance,horn_depth+e);cylinder(d=horn_hub+horn_clearance,h=horn_depth+e);cylinder(d=5.5,h=t+2*e);for (s=[-1,1])rotate([0,0,s==1?0:180])slot(horn_inner,horn_outer,horn_screw,t+2*e);}}
// PAN horn plate with sideways servo flange, open rear for body and wire.

module pan_tilt() {difference() {union() {plate(34,32,horn_plate);for (y=[-1,1])translate([-14,y*10-2,horn_plate-e])cube([27,4,35]);translate([13,0,24])rotate([0,90,0])frame();}horn_cuts();
    if (lighten)for (y=[-1,1])translate([-9,y*10-3,horn_plate+5])cube([17,6,12]);
}}
// Fork replaces the original hinge. Axis parallel to TILT shaft.
// Derived from the hinge STL of the Printables XIAO Sense Case by Greg Thomas
// (model 905838, CC BY-NC 4.0): this module is an adaptation and not MIT.
// Two ears each 5 mm; original camera tab approx 6.4 mm, clearance added.
// Print with supports under upper ear. M3 through both ears and original tab.

module camera_hook() {g=fork_gap+fork_clearance; difference() {union() {plate(30,25,horn_plate);translate([-7,8,0])cube([14,fork_offset-8+fork_radius, horn_plate+fork_ear+g]); // spine trimmed into fork below
      for (z=[0,fork_ear+g])translate([0,fork_offset,z])cylinder(r=fork_radius+2,h=fork_ear);}
    // leave bridge at y<=fork_offset-5.8, free gap around camera lug
    translate([-8,fork_offset-6,fork_ear])cube([16,15,g]);
    translate([0,fork_offset,-e])cylinder(d=fork_hole,h=horn_plate+fork_ear+g+2*e);
    // trim spine height beyond upper ear and keep back solid
    translate([-8,fork_offset-6,2*fork_ear+g])cube([16,15,10]);horn_cuts();}}

module horn_test() {difference() {plate(34,20,horn_plate);horn_cuts();}}
// Open-bottom diffuser: cylindrical sleeve, self-supporting tapered roof.
// Print open end down in translucent PLA; adjust clearance for snug slip fit.

module beacon_cap() {
  ri=(led_boss_d+cap_clearance)/2; ro=ri+cap_wall;
  z=cap_height-cap_taper; rt=ro-cap_taper;
  rotate_extrude(convexity=4)polygon([[ri,0],[ro,0],[ro,z],[rt,cap_height],[0,cap_height],[0,cap_height-cap_wall],[max(0,rt-cap_wall),cap_height-cap_wall],[ri,z-cap_wall*.414],[ri,0]]);
}

module layout() {color("SteelBlue")mast_base();color("Orange")translate([65,-22,0])pan_mount();color("SeaGreen")translate([65,35,0])pan_tilt();color("Gold")translate([0,55,0])camera_hook();color("#e8c67a",.65)translate([65,72,0])beacon_cap();}
// Schematic assembly; actual servo flange and horn height must be measured.

module servo_mock() {color("#555555")translate([-servo_l/2,-servo_w/2,-servo_under_flange])cube([servo_l,servo_w,servo_under_flange+servo_above_flange]);color("silver")translate([shaft_offset,0,servo_above_flange-1])cylinder(d=6,h=1);}

module assembly() {mast_base();color("#333333")translate([0,0,base_t+cable_chamber])difference() {cylinder(d=10,h=500);cylinder(d=8,h=500);}head_z=base_t+cable_chamber+500-head_depth;translate([0,0,head_z]) {pan_mount();color("#e8c67a",.65)translate([0,led_y,head_depth+led_boss_h])beacon_cap();}flange_z=head_z+head_depth+head_plate_t+servo_under_flange+5.8;translate([-shaft_offset,0,flange_z])servo_mock();translate([0,0,flange_z+servo_above_flange]) {pan_tilt();translate([17,0,24])rotate([0,90,0])servo_mock();translate([17+servo_above_flange,0,24-shaft_offset])rotate([-90,0,0])rotate([0,90,0]) {camera_hook();color("gray")translate([-11,-5+fork_offset+8,fork_ear+fork_clearance/2])cube([22,32,6.4]);}}}
if (part == "layout") layout();
else if (part == "mast_base") mast_base();
else if (part == "pan_mount") pan_mount();
else if (part == "pan_tilt") pan_tilt();
else if (part == "camera_hook") camera_hook();
else if (part == "beacon_cap") beacon_cap();
else if (part == "horn_test") horn_test();
else if (part == "assembly") assembly();
