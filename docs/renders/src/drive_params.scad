// Mirror of the parameters and derived values in drive-assembly.scad.
// OpenSCAD's `use` imports modules and functions, not top-level variables,
// so the render wrappers need these values in their own scope.

// Chassis
plate_h = 6;
axle_drop = 40;
wheel_d = 125;
wheel_width = 25;
wheel_hex_clearance = 0.40;
wheel_wall = 3;
wheel_web = 5;
wheel_lug = 2;
wheel_spokes = 6;
use_bushings = true;
bushing_bore_clearance = 0.45;
bushing_od_clearance = 0.10;
// TPU tire
tire_skin = 1.5;
tire_interference = 1.15;
tire_lug_clearance = 0.3;
tire_lug_width_clearance = 0.5;
tire_lip = 0.8;
tire_lip_flat = 0.4;
tire_lip_axial = tire_lip + tire_lip_flat;
tire_width_clearance = 0.3;
tire_test_width = 5;
tire_tread = true;
tread_depth = 0.6;
tread_width = 1.2;
tread_root_width = 0.6;
tread_angle = 3;
tread_pair_offset = 1.4;
// Wheel interface
hex_af = 16;
hex_len = 34;
wheel_gap = 8;
// 6002-2RS bearings
bearing_id = 15;
bearing_od = 32;
bearing_w = 9;
bearing_gap = 12;
seat_clearance = 0.20;
shaft_clearance = 0.10;
ring_contact_d = 19;
housing_od = 48;
cap_h = 3;
cap_bolt_pitch = 39;
// Drive
drive_d = 10;
drive_flat = 1.5;
drive_len = 36;
gear_module = 1;
z_small = 18;
z_large = 72;
pressure_angle = 20;
backlash_per_gear = 0.12;
gear_h = 8;
large_hub_h = 12;
// N20
motor_w = 12;
motor_h = 10;
motor_len = 25;
gearbox_len = 9;
motor_shaft_d = 3;
motor_flat = 0.5;
motor_shaft_len = 9;
motor_fit = 0.30;
motor_bore_fit = 0.12;
pinion_teeth_h = 4.5;
pinion_hub_h = 2.5;
front_stop_t = 1.5;
mesh_adjust = 1.5;
wire_hole_d = 6;

// Derived
housing_l = 2 * bearing_w + bearing_gap;
journal_d = bearing_id - shaft_clearance;
collar_z = hex_len + wheel_gap;
collar_h = 4;
front_shoulder_h = 4;
bearing_z = collar_z + collar_h + front_shoulder_h;
rear_face = bearing_z + housing_l;
retainer_nominal_h = 4;
retainer_relief = 1.5;
retainer_h = retainer_nominal_h - retainer_relief;
front_single_retainer_h = 4;
pin_d = 3.3;
pin_z = rear_face + retainer_nominal_h + pin_d / 2 + 0.5;
transition_z = pin_z + pin_d / 2 + 2;
drive_z = transition_z + 3;
shaft_len = drive_z + drive_len;
center_dist = gear_module * (z_small + z_large) / 2;
large_od = gear_module * (z_large + 2);
pinion_h = pinion_teeth_h + pinion_hub_h;
motor_face_z = drive_z + pinion_h + 2;
front_single_rear_face = bearing_z + bearing_w;
front_single_axial_play = 0.25;
front_single_shaft_len = front_single_rear_face + front_single_retainer_h + front_single_axial_play;
front_single_washer_od = 18;
front_single_washer_h = 1;
