// ARTURION-X1 ACCESSORIES V9.4 -- panels + cargo basket V7 + spaced dart holder V5
// Units: mm. OpenSCAD 2021+

/* [Part] */
part = "dart_holder"; // [dart_holder,basket,layout,face_layout,assembly,front_body,front_cover,rear_body,rear_cover,plate,plate_white,plate_black,plate_blue,plate_red]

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

/* [Cargo basket - V7] */
// Max footprint INCLUDING ears: 150 x 120. X=width, -Y=front/arm.
basket_l = 150;
basket_w = 120;
basket_h = 50;
basket_wall = 2.4;
basket_floor = 3; // minimum thickness at front, flat underside
basket_floor_rise = 3; // longitudinal rise over full depth
basket_floor_side_rise = 2; // each side rises gently toward outer edge
basket_r = 36; // rounded corners make room for ears within footprint
basket_flare = 4;
basket_entry_h = 11; // continuous L-shaped low rim
basket_front_low_start = -48; // X; transition near front-left corner
basket_right_low_end = 24; // Y; transition near rear of right side
basket_entry_ramp = 12; // horizontal length of smooth S-curve transition
basket_entry_curve_steps = 32;
basket_sweep_w = 32; // closed slot, not a notch in the top rim
basket_sweep_h = 4.5; // nominal height at middle of front
basket_sweep_corner_r = 1.5; // round all four slot corners
basket_ear_r = 7.5;
basket_ear_t = 3.2;
basket_ear_hole = 3.4; // M3 clearance
basket_ear_pitch_x = basket_l-2*basket_ear_r;
basket_ear_pitch_y = basket_w-2*basket_ear_r;
basket_ear_root_inset = 10;
// Engraving on the inside of the straight rear wall; no raised dirt traps.
basket_motto = true;
basket_motto_line1 = "Small rover.";
basket_motto_line2 = "Big curiosity.";
basket_motto_font = "Liberation Sans:style=Bold"; // same as main enclosure logo
basket_motto_size = 7;
basket_motto_depth = 0.6;
basket_motto_center_z = 31;
basket_motto_line_pitch = 12;



/* [Nerf dart holder - V5 open-bottom] */
// Three vertical foam darts; passive storage for robotic pickup.
// Overall length including both low ears: 108 mm.
dart_count = 3;
dart_d = 14.6;           // guide diameter for standard foam darts with slight clearance
dart_len = 72;           // reference only
dart_pitch = 43;         // 28.4 mm between nominal sockets; gripper access
dart_holder_h = 26;
dart_bottom = 0;         // open bottom, the plywood deck acts as the floor
dart_body_w = 22;
dart_end_margin = 12;    // rounded nose/tail, visually matching the basket
dart_flare = 0.8;       // gently flared shell, matching basket V7
dart_top_chamfer = 1.2; // lead-in opens upward
dart_ear_r = 7;
dart_ear_t = 3.2;
dart_ear_hole = 3.4;
dart_mount_pitch = 121;
dart_outer_l = 135;
dart_vent_r = 1.5;       // semicircular vent at deck level; 0 disables vents

/* [Hidden] */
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

// --- V8.9 cargo basket V7: tall rear/left walls, continuous L-rim, smooth funnel floor ---
// Flat bottom on the bed. The four mounting ears live in the rounded corners.
module basket_rounded_2d(l,w,r) {
  hull() for (x=[-l/2+r,l/2-r],y=[-w/2+r,w/2-r])
    translate([x,y]) circle(r=r);
}
module basket_section(z,inset=0) {
  d = basket_flare*(1-z/basket_h);
  basket_rounded_2d(basket_l-2*(d+inset),basket_w-2*(d+inset),basket_r-d-inset);
}
// Two shallow planes meet at X=0. No channels, grooves or openings in the floor.
function basket_floor_z(x,y)=basket_floor+basket_floor_rise*(y+basket_w/2)/basket_w+basket_floor_side_rise*abs(x)/(basket_l/2);
module basket_above_floor() {
  // Explicit intersection_for: ordinary for creates an implicit union.
  // The cavity must start above BOTH planes (max), not their minimum.
  intersection_for(s=[-1,1])
    multmatrix([[1,0,0,0],[0,1,0,0],
      [s*basket_floor_side_rise/(basket_l/2),basket_floor_rise/basket_w,1,basket_floor+basket_floor_rise/2],
      [0,0,0,1]])
      translate([-basket_l/2-3,-basket_w/2-3,0]) cube([basket_l+6,basket_w+6,basket_h+10]);
}
module basket_outer() {
  hull() {
    linear_extrude(eps) basket_section(0);
    translate([0,0,basket_h-eps]) linear_extrude(eps) basket_section(basket_h);
  }
}
module basket_cavity() {
  intersection() {
    hull() {
      linear_extrude(eps) basket_section(0,basket_wall);
      translate([0,0,basket_h+eps]) linear_extrude(eps) basket_section(basket_h+eps,basket_wall);
    }
    basket_above_floor();
  }
}
module basket_mount_ears() {
  for (sx=[-1,1],sy=[-1,1]) hull() {
    translate([sx*(basket_ear_pitch_x/2-basket_ear_root_inset),
               sy*(basket_ear_pitch_y/2-basket_ear_root_inset),0])
      cylinder(r=basket_ear_r,h=basket_ear_t);
    translate([sx*basket_ear_pitch_x/2,sy*basket_ear_pitch_y/2,0])
      cylinder(r=basket_ear_r,h=basket_ear_t);
  }
}
// Smooth tangential transition at both ends: no abrupt corners in rim silhouette.
function basket_ease(t)=t*t*(3-2*t);
module basket_entry_cut() {
  union() {
    translate([0,eps,0]) rotate([90,0,0]) linear_extrude(basket_w/2+3)
      polygon(concat(
        [for(i=[0:basket_entry_curve_steps]) let(t=i/basket_entry_curve_steps)
          [basket_front_low_start-basket_entry_ramp*(1-t),
           basket_h-(basket_h-basket_entry_h)*basket_ease(t)]],
        [[basket_l/2+3,basket_entry_h],[basket_l/2+3,basket_h+3],
         [basket_front_low_start-basket_entry_ramp,basket_h+3]]));
    translate([-eps,0,0]) rotate([90,0,90]) linear_extrude(basket_l/2+3)
      polygon(concat([[-basket_w/2-3,basket_entry_h]],
        [for(i=[0:basket_entry_curve_steps]) let(t=i/basket_entry_curve_steps)
          [basket_right_low_end+basket_entry_ramp*t,
           basket_entry_h+(basket_h-basket_entry_h)*basket_ease(t)]],
        [[basket_right_low_end+basket_entry_ramp,basket_h+3],[-basket_w/2-3,basket_h+3]]));
  }
}
module basket_sweep_profile() {
  // X / height above floor. Round rectangle with the lower edge at the floor.
  r=basket_sweep_corner_r;
  hull() for(x=[-basket_sweep_w/2+r,basket_sweep_w/2-r],
             z=[r-0.10,basket_sweep_h-r]) translate([x,z]) circle(r=r,$fn=48);
}
module basket_sweep_slot() {
  // Follow BOTH floor slopes, keeping the slot bottom flush for sweeping.
  // Intersect with the cavity's floor half-spaces so no groove is made in the floor.
  intersection() {
    basket_above_floor();
    union() for(s=[-1,1])
      multmatrix([[1,0,0,0],[0,1,0,0],
        [s*basket_floor_side_rise/(basket_l/2),basket_floor_rise/basket_w,1,basket_floor+basket_floor_rise/2],
        [0,0,0,1]])
        intersection() {
          translate([0,-basket_w/2+14,0]) rotate([90,0,0]) linear_extrude(18) basket_sweep_profile();
          translate([s==1?0:-basket_l/2,-basket_w/2-5,-1]) cube([basket_l/2,basket_w+10,basket_sweep_h+2]);
        }
  }
}
module basket_motto_cut() {
  // Map local text X/Y to global X/Z. Extrusion points into the rear wall.
  // Shear with the wall slope so engraving depth is consistent over both lines.
  k=basket_flare/basket_h;
  y0=basket_w/2-basket_flare-basket_wall;
  multmatrix([[1,0,0,0],[0,k,1,y0-0.15],[0,1,0,0],[0,0,0,1]])
    linear_extrude(basket_motto_depth+0.15)
      for(i=[0,1]) translate([0,basket_motto_center_z+(0.5-i)*basket_motto_line_pitch])
        text(i==0?basket_motto_line1:basket_motto_line2,size=basket_motto_size,
          font=basket_motto_font,halign="center",valign="center");
}
module cargo_basket() {
  assert(basket_floor>=2.4 && basket_floor_rise>=0 && basket_floor_side_rise>=0);
  assert(basket_floor+basket_floor_rise+basket_floor_side_rise<basket_entry_h && basket_entry_h<basket_h);
  assert(basket_floor+basket_sweep_h+basket_floor_side_rise*basket_sweep_w/basket_l+basket_floor_rise*(basket_flare+basket_wall+2)/basket_w+2.4<=basket_entry_h,"Slot roof too thin");
  assert(basket_r>basket_flare+basket_wall && basket_r<=min(basket_l,basket_w)/2);
  assert(basket_sweep_w/2 < basket_l/2-basket_r && 2*basket_sweep_corner_r<basket_sweep_h && basket_sweep_corner_r>0);
  assert(basket_ear_r>basket_ear_hole/2+2);
  assert(norm([basket_r-basket_ear_r,basket_r-basket_ear_r])-basket_r>=3.5,
         "Increase basket corner radius for screw access");
  assert(!basket_motto || (basket_motto_depth>=0.2 && basket_motto_depth<=basket_wall-1.6),"Motto engraving too deep");
  assert(!basket_motto || (basket_motto_center_z+basket_motto_line_pitch/2+basket_motto_size/2<basket_h-2 && basket_motto_center_z-basket_motto_line_pitch/2-basket_motto_size/2>basket_floor+basket_floor_rise+basket_floor_side_rise+2),"Motto outside rear wall");
  difference() {
    union() {basket_outer();basket_mount_ears();}
    basket_cavity();
    basket_entry_cut();
    basket_sweep_slot();
    if(basket_motto) basket_motto_cut();
    for (sx=[-1,1],sy=[-1,1])
      translate([sx*basket_ear_pitch_x/2,sy*basket_ear_pitch_y/2,-eps])
        cylinder(d=basket_ear_hole,h=basket_ear_t+2*eps);
  }
}



// --- V9.4 spaced dart storage rack V5 ---
function dart_x(i) = -dart_pitch*(dart_count-1)/2 + i*dart_pitch;
function dart_body_l() = (dart_count-1)*dart_pitch+2*dart_end_margin;
module dart_holder_section(inset=0) {
  // Rounded outer silhouette consistent with the cargo basket.
  basket_rounded_2d(dart_body_l()-2*inset,dart_body_w-2*inset,
                    dart_body_w/2-inset);
}
module dart_holder_outer() {
  hull() {
    linear_extrude(eps) dart_holder_section(dart_flare);
    translate([0,0,dart_holder_h-eps]) linear_extrude(eps) dart_holder_section();
  }
}
module dart_holder_ears() {
  for(s=[-1,1]) hull() {
    translate([s*(dart_body_l()/2-7),0,0]) cylinder(r=dart_ear_r,h=dart_ear_t);
    translate([s*dart_mount_pitch/2,0,0]) cylinder(r=dart_ear_r,h=dart_ear_t);
  }
}
module dart_base_vents() {
  // One tiny arch per socket, on front only. Open to the deck, no roof bridges.
  // Connect each guide to ambient air even when mounted on a flat deck.
  if(dart_vent_r>0) for(i=[0:dart_count-1])
    translate([dart_x(i),0,0]) rotate([90,0,0])
      cylinder(r=dart_vent_r,h=dart_body_w/2+1,$fn=48);
}
module nerf_dart_holder() {
  assert(dart_count>=1 && dart_count==floor(dart_count));
  assert(dart_mount_pitch+2*dart_ear_r<=dart_outer_l+0.001);
  assert(dart_body_l()<=dart_mount_pitch-10,"Insufficient clearance for M3 washers");
  assert(dart_body_w/2-dart_flare-dart_d/2>=2.0,"Socket side wall too thin");
  assert(dart_end_margin-dart_flare-dart_d/2>=2.0,"Socket end wall too thin");
  assert(dart_pitch-dart_d>=7.0,"Increase pitch for gripper clearance");
  difference() {
    union() {dart_holder_outer();dart_holder_ears();}
    // Open-bottom guide holes: darts stand on the robot deck, not on printed floor.
    for(i=[0:dart_count-1]) {
      translate([dart_x(i),0,-eps])
        cylinder(d=dart_d,h=dart_holder_h+2*eps);
      translate([dart_x(i),0,dart_holder_h-dart_top_chamfer])
        cylinder(d1=dart_d,d2=dart_d+2*dart_top_chamfer,h=dart_top_chamfer+eps);
    }
    dart_base_vents();
    for(s=[-1,1]) translate([s*dart_mount_pitch/2,0,-eps])
      cylinder(d=dart_ear_hole,h=dart_ear_t+2*eps);
  }
}

module layout() {
  // All parts on Z=0, open interiors visible, same geometry as individual STLs.
  color("dimgray") translate([0,8,0]) front_body();
  color("dimgray") translate([0,66,0]) rear_body();
  color("silver") translate([184,8,0]) front_cover();
  color("silver") translate([184,66,0]) rear_cover();
  translate([0,116,0]) plate();
  color("goldenrod") translate([184,174,0]) cargo_basket();
  color("khaki") translate([184,320,0]) nerf_dart_holder();
}

module face_layout() {
  // Exterior inspection; not the printing orientation.
  color("dimgray") translate([0,8,panel_t+box_depth]) rotate([0,180,0]) front_body();
  color("dimgray") translate([0,66,panel_t+box_depth]) rotate([0,180,0]) rear_body();
  color("silver") translate([184,8,0]) front_cover();
  color("silver") translate([184,66,0]) rear_cover();
  translate([0,116,0]) plate();
  color("goldenrod") translate([184,174,0]) cargo_basket();
  color("khaki") translate([184,320,0]) nerf_dart_holder();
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

if (part == "dart_holder") nerf_dart_holder();
else if (part == "basket") cargo_basket();
else if (part == "layout") layout();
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
