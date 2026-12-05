// ARTURION X1 - biblioteka obudow, V3
// Wszystkie wymiary w mm. F5/F6: korpus i pokrywa obok siebie.
/* [Widok] */
part = "layout"; // [layout,servo_box,servo_lid,assembly]
/* [PCB 20x80] */
pcb_l=80;
pcb_w=20;
pcb_t=1.6;
under_pcb=6; // wolna przestrzen pod PCB
inner_h=35; // od podlogi do spodu pokrywy
wall=2.4;
floor_t=2.4;
lid_t=2.4;
end_space=14; // miejsce na chwyt PCB i przewody na obu koncach
side_space=6; // miejsce po obu dlugich stronach PCB
rail_grip_len=22; // przerwa w prowadnicach do chwytania PCB
/* [Mocowanie i przewody] */
mount_d=3.3;
mount_ear_r=6;
mount_ear_offset=9;
wire_d=14;
wire_center_h=15;
wire_y=0;
// DIN7981 / GB845, wkret samogwintujacy 2.3 x 10
lid_screw_clear=2.6;
lid_screw_pilot=1.8;
lid_screw_len=10;
lid_boss_d=6.5;
lid_fit=0.25;
/* [Hidden] */
$fn=64;
IL=pcb_l+2*end_space;
IW=pcb_w+2*side_space;
L=IL+2*wall;
W=IW+2*wall;
H=floor_t+inner_h;
post_x=IL/2-lid_boss_d/2+0.3;
rail_w=side_space+1.2;
module ear(s){
  y=s*(W/2+mount_ear_offset);
  hull(){translate([-mount_ear_r,s*(W/2-2)-mount_ear_r,0]) cube([2*mount_ear_r,2*mount_ear_r,floor_t+1]);translate([0,y,0]) cylinder(r=mount_ear_r,h=floor_t+1);}
}
module servo_box(){
 difference(){
 union(){
  difference(){
    translate([-L/2,-W/2,0]) cube([L,W,H]);
    translate([-IL/2,-IW/2,floor_t]) cube([IL,IW,inner_h+1]);
  }
  for(s=[-1,1]){
   ear(s);
   // dwa podparcia wzdluz dlugich krawedzi PCB; bez wymagania otworow w PCB
   translate([-pcb_l/2-0.4,s>0?IW/2-rail_w:-IW/2,floor_t-0.1]) cube([pcb_l+0.8,rail_w,under_pcb+0.1]);
   // Gorne gniazda wkretow, nad przepustami; zintegrowane ze scianka.
   hull(){
    translate([s*post_x,0,H-9]) cylinder(d=lid_boss_d,h=9);
    translate([s*(IL/2+wall/2)-wall/2,-lid_boss_d/2,H-12]) cube([wall,lid_boss_d,12]);
   }
  }
 }
 for(s=[-1,1]){
  translate([0,s*(W/2+mount_ear_offset),-1]) cylinder(d=mount_d,h=floor_t+3);
  // Wybranie w prowadnicy, bez naruszania dna ani scianek.
  translate([-rail_grip_len/2,s>0?IW/2-rail_w-0.1:-IW/2,floor_t]) cube([rail_grip_len,rail_w+0.1,under_pcb+0.2]);
  // Przepusty w przeciwleglych KROTKICH sciankach.
  translate([s*(L/2-wall/2),wire_y,floor_t+wire_center_h]) rotate([0,90,0]) cylinder(d=wire_d,h=wall+2,center=true);
  // slepy otwor pilotowy pod wkret pokrywy
  translate([s*post_x,0,H-(lid_screw_len-lid_t+1)]) cylinder(d=lid_screw_pilot,h=lid_screw_len-lid_t+2);
 }
 }
}
// Pokrywa w pozycji do druku: zewnetrzna powierzchnia na stole.
module servo_lid(){
 difference(){union(){
  translate([-L/2,-W/2,0]) cube([L,W,lid_t]);
  // dwa wewnetrzne prowadniki wzdluz bokow
  for(s=[-1,1]) translate([-IL/2+2,s>0?IW/2-lid_fit-1.2:-IW/2+lid_fit,lid_t-0.05]) cube([IL-4,1.2,1.55]);
 }for(s=[-1,1]) translate([s*post_x,0,-0.1]) cylinder(d=lid_screw_clear,h=lid_t+0.2);}
}
module assembly(){
 color("steelblue") servo_box();
 color("green") translate([-pcb_l/2,-pcb_w/2,floor_t+under_pcb]) cube([pcb_l,pcb_w,pcb_t]);
 color("orange",0.45) translate([0,0,H+lid_t]) rotate([180,0,0]) servo_lid();
}
module layout(){servo_box();translate([0,W+2*(mount_ear_offset+mount_ear_r)+8,0]) servo_lid();}
if(part=="layout") layout();
else if(part=="servo_box") servo_box();
else if(part=="servo_lid") servo_lid();
else if(part=="assembly") assembly();
