// ARTURION-X1 ACCESSORIES V8.2 -- closed front and rear panels
// Units: mm. OpenSCAD 2021+

/* [Part] */
part = "layout"; // [layout,face_layout,assembly,front_body,front_cover,rear_body,rear_cover,plate,plate_white,plate_black,plate_blue,plate_red]

/* [Common panel geometry] */
panel_w = 166;
panel_h = 36;
panel_t = 3.4;
corner_r = 3;
wall_t = 2.4;
box_depth = 24; // clear behind sonar; box depth independent of mounting tabs
cover_t = 2.2;
cover_fit = 0.25;
cover_overlap_lip = 1.2;
cover_screw_d = 2.6;
cover_pilot_d = 1.8; // for DIN7981 2.3 mm self-tapping screws
cover_post_d = 7.2;
cover_post_x = 61;
cover_post_y = 7;
cover_pilot_depth = 8.3;

/* [LED 5 mm] */
led_d = 5.3;
led_flange_d = 6.5;
led_face_t = 2.2;
led_y = 18;
front_led_inner_x = 38;
front_led_outer_x = 55;
front_led_angle = 20;
down_led_angle = 45;
down_led_y = 0.2;
rear_led_first_x = 58;
rear_led_pitch = 13;
rear_led_angle = 20; // outer LEDs point outward, inner LEDs straight
angled_boss_d = 9.8;
angled_boss_h = 5.2;
angled_seat_t = 3.0;

/* [HC-SR04] */
sonar_board_w = 45.2;
sonar_board_h = 20.4;
sonar_board_t = 1.6;
sonar_y = 18;
sonar_can_pitch = 26;
sonar_can_d = 17.2;
sonar_hole_pitch_x = 41;
sonar_hole_pitch_y = 16;
sonar_pilot_d = 1.8; // DIN7981 2.3 x 6 mm, verify PCB hole clearance
sonar_pilot_depth = 4.4; // blind hole: 1 mm face remaining
sonar_adjust_x = 0.75;
sonar_adjust_y = 0.75;
sonar_standoff = 2;
sonar_pad_d = 6;

/* [Chassis attachment] */
mount_pitch = 144;
mount_w = 18;
mount_t = 5;
mount_depth = 15; // maximum tab reach from front face
mount_hole_z = 9; // screw axis 9 mm from front face
mount_m3_d = 3.5;
mount_adjust = 2; // screw axis range 7..11 mm
mount_gusset_t = 3;

/* [Single cable entry and strain relief] */
cable_hole_w = 8.5; // U-slot at upper edge of cover; opens rearwards below plywood
cable_hole_y = 29; // lower semicircle centre, from bottom of panel
strain_bridge_w = 18;
strain_bridge_h = 2.4;
strain_bridge_t = 5;
strain_y = 29.5; // clear above sonar board
strain_z = panel_t + box_depth - 8;
strain_leg_w = 3;
/* [Rear panel / registration plate] */
plate_w = 100;
plate_h = 22;
plate_base_t = 1.6; // white field
plate_relief_step = 0.2; // each colour boundary is a physical step
plate_blue_relief = plate_relief_step;
plate_black_relief = 2*plate_relief_step;
plate_white_relief = 2*plate_relief_step;
plate_red_relief = 3*plate_relief_step;
plate_border = 0.8;
plate_r = 1.4;
plate_blue_w = 12.5;
plate_pocket_t = 0.7;
plate_fit = 0.25;
plate_y = (panel_h-plate_h)/2;
plate_label = "ARTURION-X1";
plate_font = "DejaVu Sans:style=Bold";

$fn = 72;
eps = 0.02;

function inner_w() = panel_w - 2*wall_t;
function inner_h() = panel_h - 2*wall_t;
function inner_r() = max(corner_r - wall_t, 0.6);

module rounded_plate(w,h,t,r) {
  linear_extrude(t)
  hull() for (x=[-w/2+r,w/2-r], y=[r,h-r]) translate([x,y]) circle(r=r);
}

module outer_2d() { hull() for (x=[-panel_w/2+corner_r,panel_w/2-corner_r], y=[corner_r,panel_h-corner_r]) translate([x,y]) circle(r=corner_r); }

module inner_2d() { translate([0,wall_t]) hull() for (x=[-inner_w()/2+inner_r(),inner_w()/2-inner_r()], y=[inner_r(),inner_h()-inner_r()]) translate([x,y]) circle(r=inner_r()); }

module face_plate() { rounded_plate(panel_w,panel_h,panel_t,corner_r); }

module side_walls() {
  translate([0,0,panel_t-eps])
  difference() {
    rounded_plate(panel_w,panel_h,box_depth+eps,corner_r);
    translate([0,0,-eps]) linear_extrude(box_depth+2*eps) inner_2d();
  }
}

module cover_posts() {
  for (sx=[-1,1], y=[cover_post_y,panel_h-cover_post_y])
  translate([sx*cover_post_x,y,panel_t-eps]) cylinder(d=cover_post_d,h=box_depth+eps);
}

module cover_post_holes() {
  for (sx=[-1,1], y=[cover_post_y,panel_h-cover_post_y])
  translate([sx*cover_post_x,y,panel_t+box_depth-cover_pilot_depth]) cylinder(d=cover_pilot_d,h=cover_pilot_depth+eps);
}

module cover_blank() {
  // External lid; no interference with posts or mounting hangers.
  difference() {
    translate([0,0,panel_t+box_depth]) rounded_plate(panel_w,panel_h,cover_t,corner_r);
    for (sx=[-1,1], y=[cover_post_y,panel_h-cover_post_y])
    translate([sx*cover_post_x,y,panel_t+box_depth-eps]) cylinder(d=cover_screw_d,h=cover_t+2*eps);
    // Open-top U-slot for one cable; roof closes the open end.
    translate([0,cable_hole_y,panel_t+box_depth-eps]) cylinder(d=cable_hole_w,h=cover_t+2*eps);
    translate([-cable_hole_w/2,cable_hole_y,panel_t+box_depth-eps]) cube([cable_hole_w,panel_h-cable_hole_y+eps,cover_t+2*eps]);
  }
}

module strain_relief_bridge() {
  // Two full-depth legs join the face AND roof; short bridge is printable between them.
  for (s=[-1,1]) translate([s*(strain_bridge_w/2-strain_leg_w/2)-strain_leg_w/2,strain_y,panel_t-eps])
  cube([strain_leg_w,panel_h-strain_y-wall_t+0.3,strain_z+strain_bridge_t-panel_t+eps]);
  translate([-strain_bridge_w/2,strain_y,strain_z]) cube([strain_bridge_w,strain_bridge_h,strain_bridge_t]);
}

module sonar_slots(d,h) {
  for (sx=[-1,1], sy=[-1,1])
  translate([sx*sonar_hole_pitch_x/2, sonar_y+sy*sonar_hole_pitch_y/2, 0])
  hull() for (dx=[-sonar_adjust_x,sonar_adjust_x], dy=[-sonar_adjust_y,sonar_adjust_y])
  translate([dx,dy,0]) cylinder(d=d,h=h);
}

module sonar_cutouts() {
  for (s=[-1,1]) translate([s*sonar_can_pitch/2, sonar_y, -eps]) cylinder(d=sonar_can_d,h=panel_t+sonar_standoff+2*eps);
  // Four blind round pilots, accessible from the PCB side only.
  // Keep the original pad geometry and PCB seating plane unchanged.
  for (sx=[-1,1],sy=[-1,1])
  translate([sx*sonar_hole_pitch_x/2,sonar_y+sy*sonar_hole_pitch_y/2,panel_t+sonar_standoff-sonar_pilot_depth])
  cylinder(d=sonar_pilot_d,h=sonar_pilot_depth+eps);
}

module front_led_axes() {
  translate([-front_led_inner_x, led_y, 0]) children();
  translate([front_led_inner_x, led_y, 0]) children();
  translate([-front_led_outer_x, led_y, 0]) rotate([0, front_led_angle, 0]) children();
  translate([front_led_outer_x, led_y, 0]) rotate([0,-front_led_angle, 0]) children();
  translate([0, down_led_y, 0]) rotate([-down_led_angle,0,0]) children();
}

module front_led_bosses() {
  intersection() {
    front_led_axes() translate([0,0,-8]) cylinder(d=angled_boss_d,h=8+angled_boss_h);
    translate([-panel_w/2,-15,0]) cube([panel_w,panel_h+15,20]);
  }
}

module front_led_cutouts() {
  front_led_axes() {
    translate([0,0,-10]) cylinder(d=led_d,h=24);
    translate([0,0,angled_seat_t]) cylinder(d=led_flange_d,h=16);
  }
}

module rear_outer_led_axes() {
  for (s=[-1,1]) translate([s*(rear_led_first_x+rear_led_pitch),led_y,0])
  rotate([0,-s*rear_led_angle,0]) children();
}

module rear_led_bosses() {
  // Inclined flange seats, clipped flush with face-down print plane.
  intersection() {
    rear_outer_led_axes() translate([0,0,-8]) cylinder(d=angled_boss_d,h=8+angled_boss_h);
    translate([-panel_w/2,0,0]) cube([panel_w,panel_h,20]);
  }
}

module rear_led_cutouts() {
  for (s=[-1,1]) {
    translate([s*rear_led_first_x,led_y,-eps]) cylinder(d=led_d,h=panel_t+2*eps);
    translate([s*rear_led_first_x,led_y,led_face_t]) cylinder(d=led_flange_d,h=panel_t-led_face_t+eps);
  }
  rear_outer_led_axes() {
    translate([0,0,-10]) cylinder(d=led_d,h=24);
    translate([0,0,angled_seat_t]) cylinder(d=led_flange_d,h=16);
  }
}

module hanger(s) {
  xc=s*mount_pitch/2;
  translate([xc-mount_w/2,panel_h-mount_t,panel_t-eps]) cube([mount_w,mount_t,mount_depth-panel_t+eps]);
  x0=xc+s*(mount_w/2-mount_gusset_t/2)-mount_gusset_t/2;
  hull() {
    translate([x0,panel_h-17,panel_t-eps]) cube([mount_gusset_t,17,0.6]);
    translate([x0,panel_h-mount_t,panel_t-eps]) cube([mount_gusset_t,mount_t,mount_depth-panel_t+eps]);
  }
}

module hanger_holes() {
  for (s=[-1,1]) hull() for (dz=[-mount_adjust,mount_adjust])
  translate([s*mount_pitch/2,panel_h+eps,mount_hole_z+dz]) rotate([90,0,0]) cylinder(d=mount_m3_d,h=mount_t+2*eps);
}

module front_body() {
  difference() {
    union() {
      face_plate();
      side_walls();
      cover_posts();
      translate([0,0,panel_t-eps]) sonar_slots(sonar_pad_d,sonar_standoff+eps);
      front_led_bosses();
      strain_relief_bridge();
      for (s=[-1,1]) hanger(s);
    }
    sonar_cutouts();
    front_led_cutouts();
    cover_post_holes();
    hanger_holes();
  }
}

module rear_body() {
  difference() {
    union() {
      face_plate();
      side_walls();
      cover_posts();
      rear_led_bosses();
      strain_relief_bridge();
      for (s=[-1,1]) hanger(s);
    }
    rear_led_cutouts();
    cover_post_holes();
    hanger_holes();
    translate([0,plate_y-plate_fit,-eps]) rounded_plate(plate_w+2*plate_fit, plate_h+2*plate_fit, plate_pocket_t+eps, plate_r+plate_fit);
  }
}

module front_cover() { translate([0,0,-panel_t-box_depth]) cover_blank(); }

module rear_cover() { front_cover(); }

// --- V6 plate: paintable physical relief, single solid STL ---

module plate_outline() { hull() for (x=[-plate_w/2+plate_r,plate_w/2-plate_r],y=[plate_r,plate_h-plate_r]) translate([x,y]) circle(r=plate_r); }

module plate_inner() { offset(delta=-plate_border) plate_outline(); }

module plate_letters() { translate([plate_blue_w/2,plate_h/2]) resize([plate_w-plate_blue_w-2*plate_border-5,12,0]) text(plate_label,size=12,font=plate_font,halign="center",valign="center"); }

module plate_black_2d() { union() { difference() {plate_outline();plate_inner();} plate_letters(); } }

module plate_band_2d() { intersection() {plate_inner(); translate([-plate_w/2,0]) square([plate_blue_w+plate_border,plate_h]);} }

module flag_white_2d() {translate([-plate_w/2+3.1,14.4]) square([8,2.5]);}

module flag_red_2d() {translate([-plate_w/2+3.1,11.9]) square([8,2.5]);}

module country_2d() {translate([-plate_w/2+7.05,6]) text("PL",size=4.5,font=plate_font,halign="center",valign="center");}

module plate_blue_2d() {difference() {plate_band_2d();flag_white_2d();flag_red_2d();country_2d();}}

module plate_white_2d() {union() {flag_white_2d();country_2d();}}

module plate_white() {union() {linear_extrude(plate_base_t) plate_outline(); translate([0,0,plate_base_t-eps]) linear_extrude(plate_white_relief+eps) plate_white_2d();}}

module plate_black() {translate([0,0,plate_base_t]) linear_extrude(plate_black_relief) plate_black_2d();}

module plate_blue() {translate([0,0,plate_base_t]) linear_extrude(plate_blue_relief) plate_blue_2d();}

module plate_red() {translate([0,0,plate_base_t]) linear_extrude(plate_red_relief) flag_red_2d();}

module plate_mono() {
  // Nested horizontal layers avoid coincident vertical interfaces in the mono STL.
  union() {
    linear_extrude(plate_base_t) plate_outline();
    translate([0,0,plate_base_t]) linear_extrude(plate_relief_step)
    union() {plate_black_2d();plate_band_2d();}
    translate([0,0,plate_base_t+plate_relief_step]) linear_extrude(plate_relief_step)
    union() {plate_black_2d();country_2d();translate([-plate_w/2+3.1,11.9]) square([8,5]);}
    translate([0,0,plate_base_t+2*plate_relief_step]) linear_extrude(plate_relief_step) flag_red_2d();
  }
}

module plate() { if ($preview) {color("white") plate_white();color("black") plate_black();color("royalblue") plate_blue();color("red") plate_red();} else plate_mono(); }

module layout() {
  // All parts on Z=0, open interiors visible, same geometry as individual STLs.
  color("dimgray") translate([0,8,0]) front_body();
  color("dimgray") translate([0,66,0]) rear_body();
  color("silver") translate([184,8,0]) front_cover();
  color("silver") translate([184,66,0]) rear_cover();
  translate([0,116,0]) plate();
}

module face_layout() {
  // Exterior inspection; not the printing orientation.
  color("dimgray") translate([0,8,panel_t+box_depth]) rotate([0,180,0]) front_body();
  color("dimgray") translate([0,66,panel_t+box_depth]) rotate([0,180,0]) rear_body();
  color("silver") translate([184,8,0]) front_cover();
  color("silver") translate([184,66,0]) rear_cover();
  translate([0,116,0]) plate();
}

module assembly() {
  color("dimgray") front_body(); color("silver") cover_blank();
  translate([0,58,0]) {color("dimgray") rear_body(); color("silver") cover_blank();
    translate([0,plate_y,plate_pocket_t]) rotate([0,180,0]) plate();}
}
// basic sanity
assert (sonar_pilot_depth>sonar_standoff && sonar_pilot_depth<=panel_t+sonar_standoff-1+eps,"Sonar blind holes must leave 1 mm front skin");
assert (mount_depth<=15, "Mounting tabs must fit the first 15 mm");
assert (mount_hole_z-mount_adjust-mount_m3_d/2>panel_t, "Mounting slot too close to face");
assert (mount_hole_z+mount_adjust+mount_m3_d/2<mount_depth, "Mounting slot too close to tab end");
assert (panel_w/2 >= mount_pitch/2+mount_w/2);
assert (rear_led_first_x-led_flange_d/2>plate_w/2+plate_fit);
assert (rear_led_first_x+rear_led_pitch+led_flange_d/2<panel_w/2);
assert (strain_y > wall_t);
assert (strain_z > panel_t);

if (part == "layout") layout();
else if (part == "face_layout") face_layout();
else if (part == "assembly") assembly();
else if (part == "front_body") front_body();
else if (part == "front_cover") front_cover();
else if (part == "rear_body") rear_body();
else if (part == "rear_cover") rear_cover();
else if (part == "plate") plate();
else if (part == "plate_white") plate_white();
else if (part == "plate_black") plate_black();
else if (part == "plate_blue") plate_blue();
else if (part == "plate_red") plate_red();
else assert (false, "Unknown part");
