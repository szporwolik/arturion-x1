// ARTURION-X1 DRIVE V4.9 -- mm -- OpenSCAD 2021+
// Select part; F6; Export STL. Individual parts oriented for printing.
/* [Part] */
part="assembly"; // [assembly,shaft,bearing_mount,bearing_cap,inner_spacer,retainer_spacer,gear_large,gear_motor,drive_spacer,motor_mount,motor_clamp,fit_test,wheel,bushing,bushing_test,front_assembly,front_single_assembly,front_single_shaft,front_single_mount,front_single_retainer,front_shaft,front_dual_assembly,front_dual_shaft,tire,tire_fit_test,wheel_tpu_assembly]
/* [Chassis] */
plate_h=6; // [6,8]
axle_drop=40;
wheel_d=125; // [125,150,200]
wheel_width=25;
wheel_hex_clearance=0.40;
wheel_wall=3;
wheel_web=5;
wheel_lug=2;
wheel_spokes=6;
use_bushings=true;
bushing_bore_clearance=0.45; // relative to nominal bearing ID
bushing_od_clearance=0.10; // relative to nominal bearing OD
/* [TPU tire - retrofit for original wheel] */
tire_skin=1.5; // radial TPU thickness over existing lug tips
tire_interference=0.4; // diametral interference on 121 mm rim
tire_lug_clearance=0.3; // diametral clearance on 125 mm lug tips
tire_lug_width_clearance=0.5;
tire_lip=0.8; // radial retention of side lips
tire_lip_flat=0.4; // axial flat at lip tip
tire_lip_axial=tire_lip+tire_lip_flat; // 45 degree support-free transitions
tire_width_clearance=0.3;
tire_test_width=5;
/* [Indoor micro tread] */
tire_tread=true;
tread_depth=0.6; // recessed, does not increase outside diameter
tread_width=1.2; // at outer surface
tread_root_width=0.6; // trapezoidal groove, blunt edges
tread_angle=3; // degrees from axial direction, alternating between gaps
tread_pair_offset=1.4; // degrees either side of centre of each 10 degree lug gap
/* [Wheel interface] */
hex_af=16;
hex_len=34;
wheel_gap=8;
/* [6002-2RS bearings] */
bearing_id=15;
bearing_od=32;
bearing_w=9;
bearing_gap=12;
seat_clearance=0.20; // diametral; tune with fit_test
shaft_clearance=0.10; // diametral; tune with fit_test
ring_contact_d=19; // verify against actual INNER ring; must not touch seal
housing_od=48;
cap_h=3;
cap_bolt_pitch=39;
/* [Drive] */
drive_d=10;
drive_flat=1.5;
drive_len=36; // extra space for future belt pulley, currently filled by spacer
gear_module=1;
z_small=18;
z_large=72;
pressure_angle=20;
backlash_per_gear=0.12;
gear_h=8;
large_hub_h=12;
/* [N20 nominal dimensions -- measure actual motor] */
motor_w=12;
motor_h=10;
motor_len=25;
gearbox_len=9;
motor_shaft_d=3;
motor_flat=0.5;
motor_shaft_len=9;
motor_fit=0.30;
motor_bore_fit=0.12;
pinion_teeth_h=4.5;
pinion_hub_h=2.5; // M2 radial grub screw, NOT M3
front_stop_t=1.5;
mesh_adjust=1.5;
wire_hole_d=6;
$fn=96;
// local shaft axis Z; chassis underside Y=-axle_drop
housing_l=2*bearing_w+bearing_gap;
journal_d=bearing_id-shaft_clearance;
collar_z=hex_len+wheel_gap;
collar_h=4;
front_shoulder_h=4;
bearing_z=collar_z+collar_h+front_shoulder_h;
rear_face=bearing_z+housing_l;
// Keep the original shaft geometry and transverse pin position.
retainer_nominal_h=4;
retainer_relief=1.5; // [1:0.25:1.5]
retainer_h=retainer_nominal_h-retainer_relief;
// Front single bearing uses an axial M3 screw, not a transverse pin.
front_single_retainer_h=4;
pin_d=3.3;
pin_z=rear_face+retainer_nominal_h+pin_d/2+0.5;
transition_z=pin_z+pin_d/2+2;
drive_z=transition_z+3;
shaft_len=drive_z+drive_len;
center_dist=gear_module*(z_small+z_large)/2;
large_od=gear_module*(z_large+2);
pinion_h=pinion_teeth_h+pinion_hub_h;
motor_face_z=drive_z+pinion_h+2;
assert(axle_drop-large_od/2>=3,"gear too close to plate");
assert(pinion_h+front_stop_t+0.5<=motor_shaft_len,"pinion and stop exceed shaft");
assert(ring_contact_d> bearing_id+1 && ring_contact_d<25);
assert(retainer_h>=2.5 && retainer_relief>=0);
assert(bearing_gap>0 && drive_len>=large_hub_h);
echo(retainer_thickness=retainer_h,retainer_nominal_thickness=retainer_nominal_h,transverse_pin_axial_gap=pin_z-pin_d/2-rear_face-retainer_h);
echo(shaft_len=shaft_len,housing_length=housing_l,center_distance=center_dist,large_OD=large_od,gear_plate_gap=axle_drop-large_od/2,plate_underside_height=wheel_d/2+axle_drop,plate_top_height=wheel_d/2+axle_drop+plate_h);
module d_profile(d,flat,c=0){intersection(){circle(d=d+c);translate([-d,-d])square([1.5*d-flat+c/2,2*d]);}}
module n20_profile(c=0){intersection(){circle(d=motor_w+c);square([motor_w+c,motor_h+c],center=true);}}
module slot_y(d=4.3,travel=mesh_adjust,h=8){hull(){for(dx=[-travel,travel])translate([dx,0,0])rotate([-90,0,0])cylinder(d=d,h=h);}}
module shaft(driven=true){difference(){union(){
 cylinder(d=hex_af/cos(30),h=hex_len,$fn=6);
 // 45-degree transition supports the collar during vertical printing.
 translate([0,0,hex_len-.02])cylinder(d1=16.5,d2=32,h=wheel_gap+.04);
 translate([0,0,collar_z-.02])cylinder(d=32,h=collar_h+.04);
 translate([0,0,collar_z+collar_h-.02])cylinder(d=ring_contact_d,h=front_shoulder_h+.04);
 translate([0,0,bearing_z-.02])cylinder(d=journal_d,h=transition_z-bearing_z+(driven?.04:.02));
 if(driven){
 translate([0,0,transition_z-.02])cylinder(d1=journal_d,d2=drive_d,h=3.04);
 translate([0,0,drive_z-.02])linear_extrude(drive_len+.02)d_profile(drive_d,drive_flat);
 }
 }translate([0,0,pin_z])rotate([0,90,0])cylinder(d=pin_d,h=20,center=true);
 // M3 axial pilots, tap carefully; wide metal washer at each end (driven only at rear)
 translate([0,0,-.1])cylinder(d=2.6,h=12.1);
 if(driven)translate([0,0,shaft_len-12])cylinder(d=2.6,h=12.1);
}}
module bearing_mount(){difference(){union(){
 cylinder(d=housing_od,h=housing_l);
 hull(){cylinder(d=housing_od,h=housing_l);translate([-22,-axle_drop+5.9,0])cube([44,.2,housing_l]);}
 translate([-38,-axle_drop,0])cube([76,6,housing_l]);
 }
 // Bearing seats on both ends; shoulders contact outer rings only.
 translate([0,0,-1])cylinder(d=bearing_od+seat_clearance,h=bearing_w+1);
 translate([0,0,bearing_w-.02])cylinder(d=28,h=bearing_gap+.04);
 translate([0,0,bearing_w+bearing_gap])cylinder(d=bearing_od+seat_clearance,h=bearing_w+1);
 for(x=[-cap_bolt_pitch/2,cap_bolt_pitch/2])translate([x,0,-1])cylinder(d=3.4,h=housing_l+2);
 for(x=[-30,30])translate([x,-axle_drop-1,housing_l/2])rotate([-90,0,0])cylinder(d=4.3,h=8);
}}
module bearing_cap(){difference(){cylinder(d=housing_od,h=cap_h);translate([0,0,-1])cylinder(d=28,h=cap_h+2);for(x=[-cap_bolt_pitch/2,cap_bolt_pitch/2])translate([x,0,-1])cylinder(d=3.4,h=cap_h+2);}}
module ring_spacer(h){difference(){cylinder(d=ring_contact_d,h=h);translate([0,0,-1])cylinder(d=bearing_id+.25,h=h+2);}}
function pol(r,a)=[r*cos(a),r*sin(a)];
function invdeg(r,rb)=sqrt(max(0,(r/rb)*(r/rb)-1))*180/PI-acos(min(1,rb/r));
function flank(r,rb,rp,n)=90/n-backlash_per_gear/(2*rp)*180/PI+invdeg(rp,rb)-invdeg(r,rb);
module gear2d(n){
    rp=gear_module*n/2;
    rb=rp*cos(pressure_angle);
    ro=rp+gear_module;
    rr=rp-1.25*gear_module;
    rs=max(rr,rb);
    steps=12;
    fa=flank(rs,rb,rp,n);
    union(){
        circle(r=rr+0.015,$fn=max(96,n*6));
        for(i=[0:n-1]) rotate(i*360/n) polygon(concat(
            [pol(rr-0.04,-fa)],
            [for(j=[0:steps]) let(r=rs+(ro-rs)*j/steps) pol(r,-flank(r,rb,rp,n))],
            [for(j=[steps:-1:0]) let(r=rs+(ro-rs)*j/steps) pol(r,flank(r,rb,rp,n))],
            [pol(rr-0.04,fa)]));
    }
}

module gear_large(){difference(){union(){linear_extrude(gear_h)gear2d(z_large);cylinder(d=22,h=large_hub_h);}translate([0,0,-1])linear_extrude(large_hub_h+2)d_profile(drive_d,drive_flat,.20);}}
module gear_motor(){difference(){union(){linear_extrude(pinion_teeth_h)gear2d(z_small);translate([0,0,pinion_teeth_h-.02])cylinder(d=12,h=pinion_hub_h+.02);}translate([0,0,-1])linear_extrude(pinion_h+2)d_profile(motor_shaft_d,motor_flat,motor_bore_fit);
 // M2 grub screw pilot toward D flat; hand tap M2 or drill to suit.
 translate([0,0,pinion_teeth_h+pinion_hub_h/2])rotate([0,90,0])cylinder(d=1.6,h=7);
}}
module drive_spacer(){difference(){cylinder(d=18,h=drive_len-large_hub_h);translate([0,0,-1])linear_extrude(drive_len-large_hub_h+2)d_profile(drive_d,drive_flat,.2);}}
// Motor mount local origin is gearbox FACE. Motor extends +Z.
// Screw axes at X +/-10. Clamp closes from +Y, base toward -Y.
clamp_z=17;
clamp_l=12;
clamp_x=10;
module motor_mount(){difference(){union(){
 translate([-22,-axle_drop,-2])cube([44,6,45]);
 // solid saddle under metal can; gearbox Z=0..9 is open
 translate([-14,-axle_drop+5.98,gearbox_len])cube([28,axle_drop-5.98, motor_len-gearbox_len]);
 // positive front stop: touches upper part of front metal plate, not gears
 translate([-8,-axle_drop+5.98,-front_stop_t])cube([16,axle_drop-5.98-2.4,front_stop_t]);
 // rear stop tabs, open center for terminals; .4 mm axial clearance
 for(s=[-1,1])translate([s==1?4:-10,-axle_drop+5.98,motor_len+.4])cube([6,axle_drop-5.98+2,3]);
 }
 translate([0,0,gearbox_len-.05])linear_extrude(motor_len-gearbox_len+.1)n20_profile(motor_fit);
 // cable exit through base, behind rear stop
 translate([0,-axle_drop-1,33])rotate([-90,0,0])cylinder(d=wire_hole_d,h=8);
 // four adjustment slots, clear of saddle and screwdriver access
 for(x=[-17,17])for(z=[4,37])translate([x,-axle_drop-1,z])slot_y();
 // two M3 screws from clamp; side-loading hex nut pockets
 for(s=[-1,1]){
  translate([s*clamp_x,-10,clamp_z])rotate([-90,0,0])cylinder(d=3.3,h=11);
  translate([s==1?clamp_x-3:-14.1,-8.5,clamp_z-3])cube([7.1,2.8,6]);
 }
}}
module motor_clamp(){difference(){translate([-14,0,clamp_z-clamp_l/2])cube([28,8,clamp_l]);// Slightly shallow saddle: leaves a small seam gap under clamp preload.
 translate([0,-.5,clamp_z-clamp_l/2-.1])linear_extrude(clamp_l+.2)n20_profile(motor_fit);for(x=[-clamp_x,clamp_x])translate([x,-1,clamp_z])rotate([-90,0,0])cylinder(d=3.3,h=10);}}
module bearing_reference(){difference(){cylinder(d=bearing_od,h=bearing_w);translate([0,0,-1])cylinder(d=bearing_id,h=bearing_w+2);}}
module fit_test(){
 // short bearing seat test + journal gauge + N20 profile coupon
 difference(){cylinder(d=38,h=5);translate([0,0,-1])cylinder(d=bearing_od+seat_clearance,h=7);}
 translate([30,0,0])cylinder(d=journal_d,h=8);
 translate([48,0,0])difference(){cube([18,16,5],center=false);translate([9,8,-1])linear_extrude(7)n20_profile(motor_fit);}
}
// Temporary bearing substitute. Same envelope as 6002, no changes to shaft.
module bushing(extra=0){
 difference(){
  cylinder(d=bearing_od-bushing_od_clearance,h=bearing_w);
  translate([0,0,-.1]) cylinder(d=bearing_id+bushing_bore_clearance+extra,h=bearing_w+.2);
  // entry chamfers
  cylinder(d1=bearing_id+bushing_bore_clearance+extra+1,d2=bearing_id+bushing_bore_clearance+extra,h=.5);
  translate([0,0,bearing_w-.5]) cylinder(d2=bearing_id+bushing_bore_clearance+extra+1,d1=bearing_id+bushing_bore_clearance+extra,h=.5);
 }
}
module bushing_test(){for(i=[0:2]) translate([i*36,0,0]) bushing(i*.15);}
// Wheel outside face on bed. Continuous rim, six radial spokes and a through HEX socket.
// Hub is 34 mm long; projects inward 9 mm beyond 25 mm tread.
module wheel(){
 r=wheel_d/2-wheel_lug;
 hub_d=30;
 difference(){
  union(){
   difference(){cylinder(r=r,h=wheel_width);translate([0,0,-1])cylinder(r=r-wheel_wall,h=wheel_width+2);}
   cylinder(d=hub_d,h=hex_len);
   for(i=[0:wheel_spokes-1]) rotate([0,0,i*360/wheel_spokes]){
    translate([hub_d/2-1,-5,0])cube([r-hub_d/2+1,10,wheel_web]);
    // tapered radial gusset, no floating geometry
    hull(){translate([hub_d/2-1,-2.5,0])cube([2,5,14]);translate([r-wheel_wall-1,-2.5,0])cube([2,5,wheel_web]);}
   }
   for(i=[0:35]) rotate([0,0,i*10]) intersection(){
    translate([r-1,-2,0])cube([wheel_lug+1,4,wheel_width]);
    cylinder(d=wheel_d,h=wheel_width);
   }
  }
  translate([0,0,-1])cylinder(d=(hex_af+wheel_hex_clearance)/cos(30),h=hex_len+2,$fn=6);
 }
}
// V4.8: removable TPU sleeve. Existing 36 lugs engage matching pockets.
// Print flat. Side lips interrupted at the keys to make mounting easier.
module tire_keys(h){
    rim_r=wheel_d/2-wheel_lug;
    intersection(){
        translate([0,0,-0.05]) cylinder(r=wheel_d/2+tire_lug_clearance/2,h=h+0.1,$fn=360);
        union() for(i=[0:35]) rotate([0,0,i*10])
            translate([rim_r-tire_lip-2,-(4+tire_lug_width_clearance)/2,-0.05])
                cube([wheel_lug+tire_lip+4,4+tire_lug_width_clearance,h+0.1]);
    }
}
// V4.9: two shallow oblique grooves in each gap between original lug pockets.
// Axial grooves remain open on both ends; no horizontal bridges/supports.
module tire_micro_tread(h){
    ro=wheel_d/2+tire_skin;
    for(i=[0:35],s=[-1,1]){
        slope=tan(tread_angle)*(i%2==0?1:-1);
        rotate([0,0,i*10+5+s*tread_pair_offset])
            multmatrix([[1,0,0,0],[0,1,slope,-slope*h/2],[0,0,1,0],[0,0,0,1]])
                translate([0,0,-0.05]) linear_extrude(h+0.1)
                    polygon([[ro-tread_depth,-tread_root_width/2],
                        [ro+0.6,-tread_width/2-0.30],
                        [ro+0.6,tread_width/2+0.30],
                        [ro-tread_depth,tread_root_width/2]]);
    }
}
module tire(test=false){
    ri=wheel_d/2-wheel_lug-tire_interference/2;
    ro=wheel_d/2+tire_skin;
    h=test?tire_test_width:wheel_width+tire_width_clearance+2*tire_lip_axial;
    assert(tire_skin-tire_lug_clearance/2>=1.2,"Minimum wall above lug pockets");
    assert(tread_depth>0 && tread_depth<tire_skin-tire_lug_clearance/2,"Tread too deep");
    assert((wheel_d/2+tire_skin-tread_depth)*sin(5-tread_pair_offset)-tan(abs(tread_angle))*h/2-tread_width/2-0.30>(4+tire_lug_width_clearance)/2,"Grooves overlap lug keys");
    difference(){
        rotate_extrude($fn=360) polygon(test?[[ri,0],[ro,0],[ro,h],[ri,h]]:
            [[ri-tire_lip,0],[ro,0],[ro,h],[ri-tire_lip,h],
             [ri-tire_lip,h-tire_lip_flat],[ri,h-tire_lip_axial],
             [ri,tire_lip_axial],[ri-tire_lip,tire_lip_flat]]);
        tire_keys(h);
        if(tire_tread) tire_micro_tread(h);
    }
}
module wheel_tpu_assembly(){
    color("dimgray") wheel();
    color("black",0.65) translate([0,0,-tire_lip_axial-tire_width_clearance/2]) tire();
}
module assembly(driven=true){
 color("silver")shaft(driven);
 color("steelblue")translate([0,0,bearing_z])bearing_mount();
 for(z=[bearing_z-cap_h,rear_face])color("royalblue")translate([0,0,z])bearing_cap();
 for(z=[bearing_z,rear_face-bearing_w])color("gray")translate([0,0,z])if(use_bushings)bushing();else bearing_reference();
 color("seagreen")translate([0,0,bearing_z+bearing_w])ring_spacer(bearing_gap);
 color("seagreen")translate([0,0,rear_face])ring_spacer(retainer_h);
 // Transverse M3 button-head screw and nut: illustrative hardware only.
 %translate([0,0,pin_z])rotate([0,90,0])union(){
  cylinder(d=3,h=journal_d+5,center=true);
  translate([0,0,-journal_d/2-1.65])cylinder(d=5.7,h=1.65);
  translate([0,0,journal_d/2])cylinder(d=5.5/cos(30),h=2.4,$fn=6);
 }
 if(driven){
 color("orange")translate([0,0,drive_z])gear_large();
 color("gray")translate([0,0,drive_z+large_hub_h])drive_spacer();
 color("gold")translate([center_dist,0,drive_z])rotate([0,0,180/z_small])gear_motor();
 color("steelblue")translate([center_dist,0,motor_face_z])motor_mount();
 color("royalblue")translate([center_dist,0,motor_face_z])motor_clamp();
 %translate([center_dist-motor_w/2,-motor_h/2,motor_face_z])cube([motor_w,motor_h,gearbox_len]);
 %translate([center_dist,0,motor_face_z+gearbox_len])linear_extrude(motor_len-gearbox_len)n20_profile();
 }
 %translate([-45,-axle_drop-plate_h,bearing_z-6])cube([120,plate_h,130]);
 if(wheel_d==125) color("dimgray")wheel();
 else %cylinder(d=wheel_d,h=6);
}
// V4.5 ADD-ON: FRONT-LITE, one 6002 per non-driven front wheel.
// Original wheel, wheel position, axle height, two M4 mounting holes,
// bearing caps and all V4.4 parts remain unchanged.
// The mounting foot retains its original 76 x 30 mm footprint (default).
// Rear axial retention: existing-size inner-ring spacer + metal washer
// OD 18 mm + M3 screw (approx. 8-10 mm, verify engagement). The shaft
// projects 0.25 mm past the spacer so the washer seats against the shaft,
// not against the bearing/bushing stack. Check axial play after printing.
front_single_rear_face=bearing_z+bearing_w;
front_single_axial_play=0.25;
front_single_shaft_len=front_single_rear_face+front_single_retainer_h+front_single_axial_play;
front_single_washer_od=18;
front_single_washer_h=1;

module front_single_shaft(){
 difference(){
  union(){
   cylinder(d=hex_af/cos(30),h=hex_len,$fn=6);
   translate([0,0,hex_len-.02])cylinder(d1=16.5,d2=32,h=wheel_gap+.04);
   translate([0,0,collar_z-.02])cylinder(d=32,h=collar_h+.04);
   translate([0,0,collar_z+collar_h-.02])cylinder(d=ring_contact_d,h=front_shoulder_h+.04);
   translate([0,0,bearing_z-.02])cylinder(d=journal_d,h=front_single_shaft_len-bearing_z+.02);
  }
  // Same outer wheel retaining pilot; additional axial rear M3 pilot.
  translate([0,0,-.1])cylinder(d=2.6,h=12.1);
  translate([0,0,front_single_shaft_len-10])cylinder(d=2.6,h=10.1);
 }
}

module front_single_mount(){
 difference(){
  union(){
   cylinder(d=housing_od,h=bearing_w);
   hull(){cylinder(d=housing_od,h=bearing_w);translate([-22,-axle_drop+5.9,0])cube([44,.2,bearing_w]);}
   // Keep the original footprint and hole positions: no new chassis drilling.
   translate([-38,-axle_drop,0])cube([76,6,housing_l]);
   // Tapered rear reinforcement beneath the bearing/cap clearance envelope.
   hull(){
    translate([-22,-axle_drop+5.9,0])cube([44,max(.2,axle_drop-5.9-housing_od/2-1),bearing_w]);
    translate([-22,-axle_drop+5.8,housing_l-.2])cube([44,.2,.2]);
   }
  }
  translate([0,0,-1])cylinder(d=bearing_od+seat_clearance,h=bearing_w+2);
  for(x=[-cap_bolt_pitch/2,cap_bolt_pitch/2])translate([x,0,-1])cylinder(d=3.4,h=bearing_w+2);
  for(x=[-30,30])translate([x,-axle_drop-1,housing_l/2])rotate([-90,0,0])cylinder(d=4.3,h=8);
 }
}

module front_single_retainer(){ring_spacer(front_single_retainer_h);}

module front_single_assembly(){
 color("silver")front_single_shaft();
 color("steelblue")translate([0,0,bearing_z])front_single_mount();
 for(z=[bearing_z-cap_h,front_single_rear_face])color("royalblue")translate([0,0,z])bearing_cap();
 color("gray")translate([0,0,bearing_z])if(use_bushings)bushing();else bearing_reference();
 color("seagreen")translate([0,0,front_single_rear_face])front_single_retainer();
 // Hardware reference only: metal washer and M3 screw head (not printed).
 %translate([0,0,front_single_shaft_len])difference(){cylinder(d=front_single_washer_od,h=front_single_washer_h);translate([0,0,-.1])cylinder(d=3.2,h=front_single_washer_h+.2);}
 %translate([0,0,front_single_shaft_len+front_single_washer_h])cylinder(d=5.8,h=3);
 %translate([-45,-axle_drop-plate_h,bearing_z-6])cube([120,plate_h,130]);
 if(wheel_d==125) color("dimgray")wheel();
 else %cylinder(d=wheel_d,h=6);
 echo(front_single_shaft_length=front_single_shaft_len,front_single_bearings=1,front_single_axial_play=front_single_axial_play,front_single_mount_hole_z=housing_l/2,front_single_wheel_overhang=bearing_z+bearing_w/2-wheel_width/2);
}

if(part=="assembly")assembly(true);
else if(part=="shaft")shaft();
else if(part=="bearing_mount")bearing_mount();
else if(part=="bearing_cap")bearing_cap();
else if(part=="inner_spacer")ring_spacer(bearing_gap);
else if(part=="retainer_spacer")ring_spacer(retainer_h);
else if(part=="gear_large")gear_large();
else if(part=="gear_motor")gear_motor();
else if(part=="drive_spacer")drive_spacer();
else if(part=="motor_mount")translate([0,0,axle_drop])rotate([90,0,0])motor_mount();
else if(part=="motor_clamp")translate([0,0,8])rotate([-90,0,0])motor_clamp();
else if(part=="fit_test")fit_test();
else if(part=="wheel")wheel();
else if(part=="tire")tire();
else if(part=="tire_fit_test")tire(true);
else if(part=="wheel_tpu_assembly")wheel_tpu_assembly();
else if(part=="bushing")bushing();
else if(part=="bushing_test")bushing_test();
else if(part=="front_assembly")front_single_assembly();
else if(part=="front_dual_assembly")assembly(false);
else if(part=="front_shaft")front_single_shaft();
else if(part=="front_dual_shaft")shaft(false);
else if(part=="front_single_assembly")front_single_assembly();
else if(part=="front_single_shaft")front_single_shaft();
else if(part=="front_single_mount")front_single_mount();
else if(part=="front_single_retainer")front_single_retainer();
else assembly();
