// ARTURION-X1 - biblioteka obudow, V10.5 FINAL - reinforced side walls, short open cable slots
// V10: kompaktowy korpus, rozstaw PCB 66x46 M2, DRAFT podstawy do przymiarki.
// Wszystkie wymiary w mm. F5/F6: wszystkie obudowy; layout nie jest jednym zadaniem druku.
/* [Widok] */
part = "layout"; // [draft_layout,layout,servo_layout,servo_box,servo_lid,assembly,main_layout,main_frame,main_frame_draft,main_base_draft,main_front,main_rear,power_carrier,main_assembly,main_open,main_draft_open]
/* [PCB 20x80] */
pcb_l = 80;
pcb_w = 20;
pcb_t = 1.6;
under_pcb = 6; // wolna przestrzen pod PCB
inner_h = 35; // od podlogi do spodu pokrywy
wall = 2.4;
floor_t = 2.4;
lid_t = 2.4;
end_space = 14; // miejsce na chwyt PCB i przewody na obu koncach
side_space = 6; // miejsce po obu dlugich stronach PCB
rail_grip_len = 22; // przerwa w prowadnicach do chwytania PCB
/* [Mocowanie i przewody] */
mount_d = 3.3;
mount_ear_r = 6;
mount_ear_offset = 9;
wire_d = 14;
wire_center_h = 15;
wire_y = 0;
// DIN7981 / GB845, wkret samogwintujacy 2.3 x 10
lid_screw_clear = 2.6;
lid_screw_pilot = 1.8;
lid_screw_len = 10;
lid_boss_d = 6.5;
lid_fit = 0.25;
/* [PCB glowne 90x150 - pionowo, ESP po przeciwnej stronie niz V6] */
main_pcb_l = 150;
main_pcb_h = 90;
main_pcb_t = 1.6;
main_end_space = 10;           // luz 10 mm po obu koncach glownej PCB
main_bottom_space = 7; // R5: 5 mm mniej pod dolna krawedzia PCB (os Z)
main_top_space = 7; // R5: 5 mm mniej nad gorna krawedzia PCB (os Z)
main_back_space = 9;           // -15 mm; tyl slupkow y=-12 na plaszczyznie druku
main_front_space = 74.5;       // 25 mm od powierzchni PCB zasilania do panelu
main_wall = 3;
main_panel_t = 3;
main_foot_t = 4;
main_foot_extension = 14;
main_raise = 15; // wolny przeswit pod dnem, od sklejki
main_foot_pad_w = 16; // szerokosc kazdej z 4 stop
main_inward_row = "front"; // [front,rear] front = strona elementow PCB (+Y)
main_inward_inset = 20; // os M3 od bocznej krawedzi korpusu
main_inward_pad_w = 16;
main_foot_access_d = 8.5; // otwor w dnie: leb M3 i narzedzie
main_foot_overlap = 12; // podparcie pod dnem korpusu
main_pcb_hole_inset_x = 4; // SZACUNEK - zmierz osie otworow naroznych
main_pcb_hole_inset_z = 4;
main_pcb_pilot = 1.8; // wkret 2.3x10, podkladka izolacyjna jesli potrzeba
/* [Przepusty glownego PCB] */
main_esp_top_below_screw = 6; // gorna krawedz okna 6 mm ponizej osi gornej sruby PCB
main_usb_y = 12;           // od tylnej plaszczyzny PCB do osi wtyczki
main_usb_width = 22;       // szerokosc wzdluz glebokosci obudowy (Y), do przymiarki
main_usb_height = 30; // wysokosc okna, przyjeta dla ESP32 DevKit; do przymiarki
main_wire_height = 18;     // V10.5: kompaktowy przepust na przeciwleglej stronie
main_wire_bottom = 7;      // dol otworu liczony od wewnetrznego dna
main_wire_slot_depth = 39; // V10.5: glebokosc wyciecia od przedniej krawedzi korpusu
// Oba dolne przepusty otwarte do przedniego panelu (+Y).
// Pozostaje MD-main_wire_slot_depth pelnej scianki od tylu.
main_esp_cable_height = 18; // V10.5: dodatkowy otwor po stronie ESP przy podstawie
main_esp_cable_bottom = 7;
main_antenna_hole_d = 6.8;  // RP-SMA / SMA bulkhead
main_antenna_x_inset = 34;  // odsuniete od bocznej scianki i slupkow
main_antenna_y = 14;         // nad ESP, poza slupkami
main_antenna_tool_d = 24;    // wolna strefa dla nakretki i klucza, bez otworow wentylacyjnych
main_ventilation = true;
/* [Wylacznik ON/OFF - przeciwlegle do ESP] */
main_switch_d = 12.2; // nominalnie 12 mm, +0.2 mm luzu; zmierz gwint/korpus
main_switch_x = 42; // +X, przeciwlegle do ESP i nosnika zasilania
main_switch_front_inset = 31; // os od wewnetrznej plaszczyzny przedniej scianki
main_switch_tool_d = 28; // wolna strefa wokol wylacznika
/* [Przepust silnikow w dnie] */
main_motor_port_d = 14; // srednica przepustu, do dobrania do wiazki
main_motor_port_dx = 0; // wzgledem osi wylacznika
main_motor_port_dy = 0; // wzgledem osi wylacznika
main_battery_port_d = 14; // przepust baterii, lustrzany wzgledem silnikow

main_logo_text = "ARTURION-X1";
main_logo_size = 13;
/* [Drugie pietro - PCB zasilania 70x50] */
power_pcb_l = 70;
power_pcb_h = 50;
power_pcb_t = 1.6;
power_x = -36; // 4 mm do srodka wzgledem R7, poza slupkami pokryw
power_z = 37; // R5: przesuniecie -5 mm razem z glowna PCB, zachowany uklad wzgledny
power_y = 40; // tyl nosnika od plaszczyzny glownego PCB y=0
power_carrier_t = 3.5;
power_under_pcb = 6;
power_hole_inset_x = 2; // rozstaw osi 66 mm (70 mm - 2*2)
power_hole_inset_z = 2; // rozstaw osi 46 mm (50 mm - 2*2)
power_rail_w = 9;
power_boss_d = 9;
power_pcb_screw_d = 2.2; // M2, otwor przelotowy
power_nut_af = 4.3; // kieszen nakretki M2, nominalnie 4 mm AF
power_nut_depth = 1.9; // od spodu nosnika, nakretka schowana
/* [DRAFT - przymiarka, nie do jazdy] */
draft_rear_band = 1.2; // pelny obwod od strony stolu
draft_rib_w = 10;   // szerokosc zeber przy gniazdach PCB
draft_side_band = 4; // margines wokol przepustow
/* [Hidden] */
$fn = 64;
IL = pcb_l+2*end_space;
IW = pcb_w+2*side_space;
L = IL+2*wall;
W = IW+2*wall;
H = floor_t+inner_h;
post_x = IL/2-lid_boss_d/2+0.3;
rail_w = side_space+1.2;

module ear(s) {
  y=s*(W/2+mount_ear_offset);
  hull() {translate([-mount_ear_r,s*(W/2-2)-mount_ear_r,0]) cube([2*mount_ear_r,2*mount_ear_r,floor_t+1]);translate([0,y,0]) cylinder(r=mount_ear_r,h=floor_t+1);}
}

module servo_box() {
  difference() {
    union() {
      difference() {
        translate([-L/2,-W/2,0]) cube([L,W,H]);
        translate([-IL/2,-IW/2,floor_t]) cube([IL,IW,inner_h+1]);
      }
      for (s=[-1,1]) {
        ear(s);
        // dwa podparcia wzdluz dlugich krawedzi PCB; bez wymagania otworow w PCB
        translate([-pcb_l/2-0.4,s>0?IW/2-rail_w:-IW/2,floor_t-0.1]) cube([pcb_l+0.8,rail_w,under_pcb+0.1]);
        // Gorne gniazda wkretow, nad przepustami; zintegrowane ze scianka.
        hull() {
          translate([s*post_x,0,H-9]) cylinder(d=lid_boss_d,h=9);
          translate([s*(IL/2+wall/2)-wall/2,-lid_boss_d/2,H-12]) cube([wall,lid_boss_d,12]);
        }
      }
    }
    for (s=[-1,1]) {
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

module servo_lid() {
  difference() {union() {
      translate([-L/2,-W/2,0]) cube([L,W,lid_t]);
      // dwa wewnetrzne prowadniki wzdluz bokow
      for (s=[-1,1]) translate([-IL/2+2,s>0?IW/2-lid_fit-1.2:-IW/2+lid_fit,lid_t-0.05]) cube([IL-4,1.2,1.55]);
    }for (s=[-1,1]) translate([s*post_x,0,-0.1]) cylinder(d=lid_screw_clear,h=lid_t+0.2);}
}

module assembly() {
  color("steelblue") servo_box();
  color("green") translate([-pcb_l/2,-pcb_w/2,floor_t+under_pcb]) cube([pcb_l,pcb_w,pcb_t]);
  color("orange",0.45) translate([0,0,H+lid_t]) rotate([180,0,0]) servo_lid();
}

module layout() {servo_box();translate([0,W+2*(mount_ear_offset+mount_ear_r)+8,0]) servo_lid();}

// ===== GLOWNY KONTROLER V10.5 =====
// PCB zamontowana pionowo. W tej wersji przyjmujemy orientacje z ESP po przeciwnej stronie niz V6.
// -X = strona ESP / USB / antena. +X = strona szerokiego przepustu.
ML = main_pcb_l+2*main_end_space+2*main_wall;
MH = main_foot_t+main_bottom_space+main_pcb_h+main_top_space+main_wall;
MY0 = -main_back_space;
MY1 = main_pcb_t+main_front_space;
MYB = MY0-main_wall;
MYF = MY1+main_wall;
MD = MYF-MYB;
MCY = (MYB+MYF)/2;
MSWY = MY1-main_switch_front_inset;
MMX = main_switch_x+main_motor_port_dx;
MMY = MSWY+main_motor_port_dy;
MBX = -MMX; // odbicie wzgledem osi X=0
MBY = MMY;
MZ = main_foot_t+main_bottom_space;
ESP_TOP = MZ+main_pcb_h-main_pcb_hole_inset_z-main_esp_top_below_screw;
ESP_BOTTOM = ESP_TOP-main_usb_height;
ESP_CENTER = (ESP_TOP+ESP_BOTTOM)/2;
MBOSS = 7;
MPOSTX = ML/2-main_wall-2.6;
MPOSTZ0 = main_foot_t+2.6;
MPOSTZ1 = MH-main_wall-2.6;
PX = power_pcb_l/2+2;
PZ0 = main_foot_t+4;
PZ1 = MH-main_wall-4;
PZB = power_z-power_pcb_h/2;
PZT = power_z+power_pcb_h/2;
PBOARDY = power_y+power_carrier_t+power_under_pcb;
assert (power_y-main_pcb_t>=30,"Za mala przestrzen pod drugim pietrem");
assert (MY1-PBOARDY-power_pcb_t>=25-0.001,"Za mala przestrzen nad modulem zasilania");
assert (abs(power_x)+PX+power_rail_w/2<ML/2-main_wall,"Nosnik za blisko scianki");
assert (PZB>=main_foot_t && PZT<=MH-main_wall,"PCB zasilania poza przestrzenia wewnetrzna");
assert (ESP_TOP<=MZ+main_pcb_h-main_pcb_hole_inset_z-6+0.001,"Okno ESP za wysoko");
assert (ESP_BOTTOM>main_foot_t+main_esp_cable_bottom+main_esp_cable_height,"Okno ESP przecina przepust dolny");
assert (main_antenna_x_inset>=main_wall+main_antenna_tool_d/2,"Brak miejsca na nakretke anteny");
assert (main_antenna_y-main_antenna_tool_d/2>MYB && main_antenna_y+main_antenna_tool_d/2<MYF,"Brak miejsca na narzedzie anteny");
assert (abs(main_switch_x)+main_switch_tool_d/2<ML/2-main_wall,"Wylacznik za blisko boku");
assert (MSWY-main_switch_tool_d/2>MY0 && MSWY+main_switch_tool_d/2<MY1,"Brak miejsca wokol wylacznika");
assert (main_motor_port_d/2+abs(MMX)<ML/2-main_wall,"Przepust silnikow za blisko boku");
assert (MMY-main_motor_port_d/2>MYB && MMY+main_motor_port_d/2<MYF,"Przepust silnikow poza dnem");
assert (main_battery_port_d/2+abs(MBX)<ML/2-main_wall,"Przepust baterii za blisko boku");
assert (MBY-main_battery_port_d/2>MYB && MBY+main_battery_port_d/2<MYF,"Przepust baterii poza dnem");
assert (main_wire_slot_depth>=4 && main_wire_slot_depth<=MD/2,"Przepust za dlugi lub za krotki");
assert (min(main_wire_height,main_esp_cable_height)>=4,"Przepust za niski dla promienia 2 mm");
assert (power_nut_depth<power_carrier_t,"Za gleboka kieszen nakretki");

// Otwory wzdluz osi Y; dodatnie h od y0 w kierunku +Y.

module ycyl(x,y0,z,d,h) {translate([x,y0,z]) rotate([-90,0,0]) cylinder(d=d,h=h);}
// Prostokat zaokraglony w plaszczyznie YZ, wycinany wzdluz X.

module x_port(x,y,z,w,h,r=2) {
  hull() for (dy=[-1,1],dz=[-1,1]) translate([x,y+dy*(w/2-r),z+dz*(h/2-r)]) rotate([0,90,0]) cylinder(r=r,h=main_wall+2,center=true);
}
// Krotki otwarty przepust od przedniej krawedzi (+Y), V10.5.
// Zaokraglony koniec od tylu, przedni koniec wyprowadzony POZA korpus.
// Po odkreceniu panelu mozna wlozyc gotowa wiazke bez przeciagania wtyczek.

module open_wire_port(x,z_bottom,h,r=2) {
  y0=MYF-main_wire_slot_depth;
  y1=MYF+r+1;
  hull() for (y=[y0+r,y1],z=[z_bottom+r,z_bottom+h-r])
  translate([x,y,z]) rotate([0,90,0]) cylinder(r=r,h=main_wall+2,center=true);
}
// Dwie lapy wewnetrzne: stopa na sklejce, otwor dostepowy przez dno.
function foot_inward(row)=main_inward_row=="front" ? row==1 : row==-1;
function foot_y(row)=row==1 ? MYF-11 : MYB+11;
function foot_x(row)=foot_inward(row)?ML/2-main_inward_inset:ML/2+main_foot_extension/2;
// V10.2: pelne prostokatne stopy, bez skosow i podciec.
// Od sklejki do dna korpusu; stopien M3 / otwor dostepowy.

module main_mount_foot(s,row) {
  y=foot_y(row); x=foot_x(row);
  lo=foot_inward(row)?x-main_inward_pad_w/2:ML/2-main_foot_overlap;
  hi=foot_inward(row)?ML/2:ML/2+main_foot_extension;
  scale([s,1,1]) translate([lo,y-main_foot_pad_w/2,-main_raise])
  cube([hi-lo,main_foot_pad_w,main_raise+0.2]);
}

module main_frame_upright() {
  difference() {
    union() {
      // Rama z otwartym przodem i tylem
      difference() {
        translate([-ML/2,MYB,0]) cube([ML,MD,MH]);
        translate([-ML/2+main_wall,MYB-1,main_foot_t]) cube([ML-2*main_wall,MD+2,MH-main_foot_t-main_wall]);
      }
      // Cztery stopy: dolna powierzchnia na sklejce, dno obudowy 15 mm wyzej.
      // Wzmocnienia od spodu, otwory i dostep do lebkow poza obrysem korpusu.
      for (s=[-1,1],row=[-1,1]) main_mount_foot(s,row);
      // Ciagle narozne slupki na wkret kazdego panelu.
      for (s=[-1,1],z=[MPOSTZ0,MPOSTZ1]) ycyl(s*MPOSTX,MYB,z,MBOSS,MD);
      // Cztery male podpory pod PCB. Zostawiamy duzo miejsca po obu stronach.
      for (s=[-1,1],q=[0,1]) {
        x=s*(main_pcb_l/2-main_pcb_hole_inset_x);
        z=MZ+(q?main_pcb_h-main_pcb_hole_inset_z:main_pcb_hole_inset_z);
        ycyl(x,-12,z,9,12);
        if (q==0) translate([x-4.5,-12,main_foot_t-0.1]) cube([9,12,z-main_foot_t+0.2]);
        else translate([x-4.5,-12,z-0.1]) cube([9,12,MH-main_wall-z+0.2]);
      }
      // Cztery gniazda nosnika, podparte podloga i dachem; nie lacza sie z PCB.
      for (dx=[-PX,PX],z=[PZ0,PZ1]) {
        x=power_x+dx;
        ycyl(x,power_y-10,z,9,10);
        translate([x-4.5,power_y-10,z==PZ0?main_foot_t-0.1:z])
        cube([9,10,z==PZ0?PZ0-main_foot_t+0.1:MH-main_wall-PZ1+0.1]);
      }
    }
    // Przelotowe otwory w stopach; lebki dostepne z gory.
    for (s=[-1,1],row=[-1,1]) {
      translate([s*foot_x(row),foot_y(row),-main_raise-0.1]) cylinder(d=mount_d,h=main_foot_t+0.3);
      // Wszystkie stopy maja pionowa kieszen na leb i narzedzie.
      translate([s*foot_x(row),foot_y(row),-main_raise+main_foot_t]) cylinder(d=main_foot_access_d,h=main_raise+0.2);
    }
    // USB serwisowe po stronie ESP (-X).
    x_port(-ML/2+main_wall/2,main_usb_y,ESP_CENTER,main_usb_width,main_usb_height,2);
    // Dodatkowy otwor przewodow po tej samej stronie (-X), przy podstawie.
    open_wire_port(-ML/2+main_wall/2,main_foot_t+main_esp_cable_bottom,main_esp_cable_height);
    // Szeroki przepust po stronie przeciwnej (+X) przy podstawie.
    open_wire_port(ML/2-main_wall/2,main_foot_t+main_wire_bottom,main_wire_height);
    // Wylacznik na dachu, po stronie bez drugiego PCB, blisko przodu.
    translate([main_switch_x,MSWY,MH-main_wall-0.1])
    cylinder(d=main_switch_d,h=main_wall+0.2);
    // Przepust pionowy przez dno do silnikow, pod wylacznikiem.
    translate([MMX,MMY,-0.1]) cylinder(d=main_motor_port_d,h=main_foot_t+0.2);
    // Drugi przepust w dnie: kabel akumulatora, lustrzanie do silnikow.
    translate([MBX,MBY,-0.1]) cylinder(d=main_battery_port_d,h=main_foot_t+0.2);
    // Otwor anteny w dachu, nad strona ESP.
    translate([-ML/2+main_antenna_x_inset,main_antenna_y,MH-main_wall-0.1]) cylinder(d=main_antenna_hole_d,h=main_wall+0.2);
    for (dx=[-PX,PX],z=[PZ0,PZ1]) ycyl(power_x+dx,power_y-8,z,lid_screw_pilot,8.2);
    // Slepe otwory pilotowe paneli. Dwa niezalezne komplety po 4.
    for (s=[-1,1],z=[MPOSTZ0,MPOSTZ1]) {
      ycyl(s*MPOSTX,MYB-0.1,z,lid_screw_pilot,8.5);
      ycyl(s*MPOSTX,MYF-8.4,z,lid_screw_pilot,8.5);
    }
    // Slepe otwory pod PCB (od czola slupkow).
    for (s=[-1,1],q=[0,1]) ycyl(s*(main_pcb_l/2-main_pcb_hole_inset_x),-10.6,MZ+(q?main_pcb_h-main_pcb_hole_inset_z:main_pcb_hole_inset_z),main_pcb_pilot,10.8);
    // Wentylacja tylko na przedniej gornej czesci ramy.
    if (main_ventilation) for (x=[-54:12:54])
    // Omin strefy montazowe z zapasem na nakretke, podkladke i narzedzie.
    if (norm([x-(-ML/2+main_antenna_x_inset),main_antenna_y-min(23,max(10,main_antenna_y))])>main_antenna_tool_d/2+2.75 &&
    norm([x-main_switch_x,MSWY-min(23,max(10,MSWY))])>main_switch_tool_d/2+2.75)
    hull() for (y=[10,23]) translate([x,y,MH-main_wall-0.1]) cylinder(d=3.5,h=main_wall+0.2);
  }
}
// Rama do druku na otwartym tyle, wysokosc wydruku = glebokosc obudowy.

module main_frame() {translate([0,MH/2,-MYB]) rotate([90,0,0]) main_frame_upright();}

// DRAFT: maska odchudzajaca oryginal V7, bez przesuwania interfejsow.
// Pozostawia tylna ramke, narozniki, stopy, gniazda PCB i drugiego pietra,
// otwor anteny i wszystkie przepusty. Przedni panel mozna przymierzyc na slupkach.
// Nie jest to obudowa uzytkowa. Podpory w slicerze w razie potrzeby.

module draft_xrib(x,w) {
  translate([x-w/2,MYB-1,-main_raise-1]) cube([w,MD+2,MH+main_raise+2]);
}
// FAST DRAFT: tylko szablon mechaniczny. W osi druku Y konczymy przy
// powierzchni mocowania drugiego pietra (power_y). Wyjatek: stopy i waskie
// belki dolne na calej glebokosci, zeby zachowac wszystkie otwory M3.

module main_frame_draft_upright() {
  intersection() {
    main_frame_upright();
    union() {
      // Cienka tylna ramka ustala obrys X/Z.
      translate([-ML/2-0.1,MYB-0.1,-0.1]) cube([ML+0.2,draft_rear_band+0.1,MH+0.2]);
      // Tylko cztery lokalne maski stop; NIE przecinamy calego dna.
      // Kazda maska zachowuje oryginalna stope, zebro i styk z dnem.
      for (s=[-1,1],row=[-1,1]) scale([s,1,1]) {
        lo=foot_inward(row)?foot_x(row)-main_inward_pad_w/2:ML/2-main_foot_overlap;
        hi=foot_inward(row)?ML/2:ML/2+main_foot_extension;
        translate([lo-0.1,foot_y(row)-main_foot_pad_w/2-0.1,-main_raise-0.1])
        cube([hi-lo+0.2,main_foot_pad_w+0.2,main_raise+main_foot_t+0.2]);
      }
      for (s=[-1,1]) {
        // Waskie belki przy stopach, nie pelne dno.
        translate([s>0?ML/2-main_foot_overlap-0.1:-ML/2-0.1,MYB-0.1,-0.1])
        cube([main_foot_overlap+0.2,MD+0.2,main_foot_t+0.2]);
        // Oryginalne podpory glownej PCB; tylko do czola slupkow y=0.
        translate([s*(main_pcb_l/2-main_pcb_hole_inset_x)-5,MYB-0.1,-0.1])
        cube([10,-MYB+0.1,MH+0.2]);
      }
      // Oryginalne podpory drugiego pietra; zachowac cale czola i otwory.
      // Nosnik power_carrier drukowany osobno, w draft_layout obok korpusu.
      for (dx=[-PX,PX]) translate([power_x+dx-5,MYB-0.1,-0.1])
      cube([10,power_y-MYB+0.1,MH+0.2]);
      // Wzornik wylacznika na dachu, lokalna belka do tylnej ramki.
      translate([main_switch_x-main_switch_tool_d/2,MYB-0.1,MH-main_wall-0.1])
      cube([main_switch_tool_d,MSWY+main_switch_tool_d/2-MYB+0.1,main_wall+0.2]);
      // Lokalny wzornik przepustu silnikow, laczony z boczna belka dna.
      hull() {
        translate([MMX,MMY,-0.1]) cylinder(d=main_motor_port_d+6,h=main_foot_t+0.2);
        translate([ML/2-main_foot_overlap,MMY-5,-0.1]) cube([3,10,main_foot_t+0.2]);
      }
      // Lokalny wzornik przepustu baterii, polaczony z przeciwlegla belka.
      hull() {
        translate([MBX,MBY,-0.1]) cylinder(d=main_battery_port_d+6,h=main_foot_t+0.2);
        translate([-ML/2+main_foot_overlap-3,MBY-5,-0.1]) cube([3,10,main_foot_t+0.2]);
      }
      // Malutki wzornik otworu anteny, polaczony z tylna ramka.
      translate([-ML/2+main_antenna_x_inset-main_antenna_tool_d/2,MYB-0.1,MH-main_wall-0.1])
      cube([main_antenna_tool_d,main_antenna_y+main_antenna_tool_d/2-MYB+0.1,main_wall+0.2]);
      // Lokalny wzornik USB: zachowuje ramke i jeden lacznik do tylu.
      translate([-ML/2-0.1,MYB-0.1,ESP_BOTTOM-3])
      cube([main_wall+0.2,main_usb_y+main_usb_width/2+3-MYB+0.1,main_usb_height+6]);
    }
  }
}
// DRAFT PODSTAWY: dokladna dolna plyta, otwory silnikow i baterii, wszystkie 4 stopy.
// Odwrocony do druku: wewnetrzna powierzchnia dna na stole, stopy do gory.
// Brak scian, nosnika PCB i dachu. Do przymiarki odwrocic do pozycji roboczej.

module main_base_draft_upright() {
  intersection() {
    main_frame_upright();
    translate([-ML/2-main_foot_extension-1,MYB-1,-main_raise-1])
    cube([ML+2*main_foot_extension+2,MD+2,main_raise+main_foot_t+1]);
  }
}

module main_base_draft() {
  translate([0,0,main_foot_t]) mirror([0,0,1]) main_base_draft_upright();
}

module main_frame_draft() {translate([0,MH/2,-MYB]) rotate([90,0,0]) main_frame_draft_upright();}
// Oba elementy do przymiarki na stole, nie nakladaja sie na siebie.

module draft_layout() {
  main_frame_draft();
  translate([0,MH/2+main_raise+12-PZ0+power_rail_w/2,0]) power_carrier();
}

module main_draft_open() {
  color("steelblue") main_frame_draft_upright();
  color("green") translate([-main_pcb_l/2,0,MZ]) cube([main_pcb_l,main_pcb_t,main_pcb_h]);
  color("dimgray") translate([-main_pcb_l/2,main_pcb_t+9,ESP_TOP-28]) cube([55,5,28]);
  color("orange") power_installed();
  color("seagreen") translate([power_x-power_pcb_l/2,PBOARDY,PZB]) cube([power_pcb_l,power_pcb_t,power_pcb_h]);
}

module rear_logo() {
  linear_extrude(height=0.8)
  text(main_logo_text,size=main_logo_size,font="Liberation Sans:style=Bold",halign="center",valign="center",spacing=1.05);
}

// Panele drukowane plasko, zewnetrzna strona na stole.

module main_panel(front=true) {
  if (front) {
    difference() {
      translate([-ML/2,0,0]) cube([ML,MH,main_panel_t]);
      for (s=[-1,1],z=[MPOSTZ0,MPOSTZ1]) translate([s*MPOSTX,z,-0.1]) cylinder(d=lid_screw_clear,h=main_panel_t+0.2);
      if (main_ventilation) for (x=[-54:12:54],z=[34,74]) hull() for (dz=[-9,9]) translate([x,z+dz,-0.1]) cylinder(d=3,h=main_panel_t+0.2);
    }
  } else {
    union() {
      difference() {
        translate([-ML/2,0,0]) cube([ML,MH,main_panel_t]);
        for (s=[-1,1],z=[MPOSTZ0,MPOSTZ1]) translate([s*MPOSTX,z,-0.1]) cylinder(d=lid_screw_clear,h=main_panel_t+0.2);
      }
      // Tylna pokrywa bez wentow, z napisem.
      translate([0,MH*0.53,main_panel_t]) rear_logo();
    }
  }
}

module main_front() {main_panel(true);} // panel z wentylacja

module main_rear() {main_panel(false);} // panel bez wentow, z logo
// Druk nosnika na plasko; otwarty srodek zapewnia dostep i przeplyw powietrza.

module power_carrier() {
  difference() {
    union() {
      for (dx=[-PX,PX]) {
        translate([dx-power_rail_w/2,PZ0,0]) cube([power_rail_w,PZ1-PZ0,power_carrier_t]);
        for (z=[PZ0,PZ1]) translate([dx,z,0]) cylinder(d=power_rail_w,h=power_carrier_t);
      }
      for (z=[PZB+power_hole_inset_z,PZT-power_hole_inset_z]) {
        translate([-PX,z-power_rail_w/2,0]) cube([2*PX,power_rail_w,power_carrier_t]);
        for (dx=[-power_pcb_l/2+power_hole_inset_x,power_pcb_l/2-power_hole_inset_x])
        translate([dx,z,power_carrier_t-0.1]) cylinder(d=power_boss_d,h=power_under_pcb+0.1);
      }
    }
    for (dx=[-PX,PX],z=[PZ0,PZ1]) translate([dx,z,-0.1]) cylinder(d=lid_screw_clear,h=power_carrier_t+0.2);
    for (dx=[-power_pcb_l/2+power_hole_inset_x,power_pcb_l/2-power_hole_inset_x],z=[PZB+power_hole_inset_z,PZT-power_hole_inset_z]) {
      translate([dx,z,-0.1]) cylinder(d=power_pcb_screw_d,h=power_carrier_t+power_under_pcb+0.2);
      translate([dx,z,-0.1]) cylinder(d=power_nut_af/cos(30),h=power_nut_depth+0.1,$fn=6);
    }
  }
}

module power_installed() {
  translate([power_x,power_y,0]) rotate([90,0,0]) mirror([0,0,1]) power_carrier();
}

module main_assembly(open=false) {
  color("steelblue") main_frame_upright();
  color("green") translate([-main_pcb_l/2,0,MZ]) cube([main_pcb_l,main_pcb_t,main_pcb_h]);
  // Makieta ESP na goldpinach; pozycja i wysokosc pogladowe.
  color("dimgray") translate([-main_pcb_l/2,main_pcb_t+9,ESP_TOP-28]) cube([55,5,28]);
  color("orange") power_installed();
  color("seagreen") translate([power_x-power_pcb_l/2,PBOARDY,PZB]) cube([power_pcb_l,power_pcb_t,power_pcb_h]);
  if (!open) {
    color("orange",0.25) translate([0,MYF+main_panel_t,0]) rotate([90,0,0]) main_front();
    color("gainsboro",0.25) translate([0,MYB,0]) rotate([90,0,0]) main_rear();
  }
  color("gold") translate([-ML/2+main_antenna_x_inset,main_antenna_y,MH]) cylinder(d=6,h=9);
}

module main_layout() {
  main_frame();
  translate([0,MH/2+main_raise+12,0]) main_front();
  translate([0,MH/2+main_raise+12+MH+10,0]) main_rear();
  translate([ML/2+PX+power_rail_w+15,MH/2+12-PZ0,0]) power_carrier();
}

module full_layout() {
  main_layout();
  translate([ML/2+2*PX+2*power_rail_w+L/2+42,-MH/2+W/2+15,0]) layout();
}
if (part == "draft_layout") draft_layout();
else if (part == "layout") full_layout();
else if (part == "servo_layout") layout();
else if (part == "servo_box") servo_box();
else if (part == "servo_lid") servo_lid();
else if (part == "assembly") assembly();
else if (part == "main_layout") main_layout();
else if (part == "main_frame") main_frame();
else if (part == "main_front") main_front();
else if (part == "main_rear") main_rear();
else if (part == "power_carrier") power_carrier();
else if (part == "main_assembly") main_assembly();
else if (part == "main_open") main_assembly(true);
else if (part == "main_frame_draft") main_frame_draft();
else if (part == "main_draft_open") main_draft_open();
else if (part == "main_base_draft") main_base_draft();