
/*
    SUNLU CARDBOARD CAR - V2
    Modular wheel and drive shaft

    Wszystkie wymiary w mm.

    Elementy:
    - pusta piasta z zebrami
    - niezalezny wal szesciokatny
    - dwie podkladki slizgowe
    - koncowka napedowa D-shaft
    - opcjonalny czpien blokujacy
*/

$fn = 120;

// "all", "assembly", "hub", "shaft",
// "washer", "pin", "test_ring"

part = "all";

// =====================================
// PIASTA SZPULI
// =====================================

// Srednica otworu szpuli
spool_id = 55;

// Luz montazowy na srednicy
hub_clearance = 0.4;
hub_od = spool_id - hub_clearance;

// Dlugosc osadzenia w szpuli
hub_length = 30;

// Grubosc zewnetrznej scianki
hub_wall = 3;

// Kolnierz oporowy
flange_d = 65;
flange_h = 4;

// Zebrowanie wewnetrzne
rib_count = 6;
rib_thickness = 3;

// Centralne gniazdo walu
socket_od = 26;

// =====================================
// POLACZENIE WALU Z PIASTA
// =====================================

// Wymiar szesciokata miedzy plaszczyznami
hex_af = 16;

// Luz gniazda szesciokatnego
hex_clearance = 0.4;

// Dlugosc osadzenia walu
hex_length = hub_length;

// =====================================
// WAL
// =====================================

shaft_d = 16;

// Kolnierz oporowy walu
shaft_stop_d = 32;
shaft_stop_h = 4;

// Odstep kola od nadwozia
wheel_spacing = 8;

// =====================================
// KARTON I PODKLADKI
// =====================================

cardboard_h = 5;

washer_d = 45;
washer_h = 3;
washer_clearance = 0.6;

// Luz osiowy po zlozeniu
axial_clearance = 0.8;

// =====================================
// ZABEZPIECZENIE WALU
// =====================================

// Otwor pod srube M3 lub czpien
pin_d = 3;
pin_clearance = 0.4;

pin_length = 24;
pin_head_d = 7;
pin_head_h = 3;

// Material za otworem
pin_edge = 3;

// =====================================
// KONCOWKA NAPEDOWA
// =====================================

// Srednica koncowki
drive_d = 10;

// Dlugosc uzytkowa
drive_length = 25;

// Glebokosc splaszczenia D-shaft
drive_flat = 1.5;

// Przejscie z fi16 na fi10
drive_transition = 3;

// =====================================
// WYMIARY WYLICZANE
// =====================================

hub_h = hub_length + flange_h;

stop_z = hex_length + flange_h
         + wheel_spacing;

bearing_z = stop_z + shaft_stop_h;

bearing_stack = 2 * washer_h
                + cardboard_h;

pin_z = bearing_z
        + bearing_stack
        + axial_clearance
        + (pin_d + pin_clearance)/2;

drive_z = pin_z
          + (pin_d + pin_clearance)/2
          + pin_edge;

// =====================================
// FUNKCJE POMOCNICZE
// =====================================

// Szesciokat definiowany wymiarem
// miedzy przeciwleglymi plaszczyznami

module hex_prism(af, h) {
    cylinder(
        d = af / cos(30),
        h = h,
        $fn = 6
    );
}

// =====================================
// PUSTA PIASTA Z ZEBRAMI
// =====================================

module hub() {

    difference() {

        union() {

            // Zewnetrzna tuleja
            difference() {

                cylinder(
                    d = hub_od,
                    h = hub_length
                );

                translate([0,0,-1])
                    cylinder(
                        d = hub_od - 2*hub_wall,
                        h = hub_length + 2
                    );
            }

            // Kolnierz oporowy - pusty
            translate([0,0,hub_length])
                difference() {

                    cylinder(
                        d = flange_d,
                        h = flange_h
                    );

                    translate([0,0,-1])
                        cylinder(
                            d = hub_od - 2*hub_wall,
                            h = flange_h + 2
                        );
                }

            // Centralna tuleja walu
            cylinder(
                d = socket_od,
                h = hub_h
            );

            // Z e b r a
            for (i = [0:rib_count-1]) {

                rotate([0,0,i*360/rib_count])

                    translate([
                        0,
                        -rib_thickness/2,
                        0
                    ])

                        cube([
                            hub_od/2 - hub_wall/2,
                            rib_thickness,
                            hub_h
                        ]);
            }
        }

        // Gniazdo szesciokatne
        translate([0,0,-1])
            hex_prism(
                hex_af + hex_clearance,
                hub_h + 2
            );
    }
}

// =====================================
// KONCOWKA D-SHAFT
// =====================================

module d_shaft(d, h, flat) {

    difference() {

        cylinder(d=d, h=h);

        // Splaszczenie jednej strony
        translate([
            d/2-flat,
            -d,
            -1
        ])
            cube([
                d,
                2*d,
                h+2
            ]);
    }
}

// =====================================
// OSOBNY WAL
// =====================================

module shaft() {

    difference() {

        union() {

            // Szesciokat laczacy z piasta
            hex_prism(
                hex_af,
                hex_length + flange_h
            );

            // Dystans pomiedzy piasta
            // a kolnierzem oporowym
            translate([0,0,hex_length+flange_h])
                cylinder(
                    d = shaft_d,
                    h = wheel_spacing
                );

            // Kolnierz oporowy
            translate([0,0,stop_z])
                cylinder(
                    d = shaft_stop_d,
                    h = shaft_stop_h
                );

            // Powierzchnia lozyskowania
            translate([0,0,bearing_z])
                cylinder(
                    d = shaft_d,
                    h = drive_z-bearing_z
                );

            // Przejscie srednic
            translate([0,0,drive_z])
                cylinder(
                    d1 = shaft_d,
                    d2 = drive_d,
                    h = drive_transition
                );

            // Koncowka do przyszlego napedu
            translate([
                0,0,
                drive_z + drive_transition
            ])
                d_shaft(
                    drive_d,
                    drive_length,
                    drive_flat
                );
        }

        // Poprzeczny otwor zabezpieczajacy
        translate([0,0,pin_z])
            rotate([0,90,0])
                cylinder(
                    d = pin_d+pin_clearance,
                    h = shaft_d+4,
                    center = true
                );
    }
}

// =====================================
// PODKLADKA SLIZGOWA
// =====================================

module washer() {

    difference() {

        cylinder(
            d = washer_d,
            h = washer_h
        );

        translate([0,0,-1])
            cylinder(
                d = shaft_d+washer_clearance,
                h = washer_h+2
            );
    }
}

// =====================================
// OPCJONALNY CZPIEN DRUKOWANY
// =====================================

module pin() {

    cylinder(
        d = pin_head_d,
        h = pin_head_h
    );

    translate([0,0,pin_head_h])
        cylinder(
            d = pin_d,
            h = pin_length
        );
}

// =====================================
// PIERSCIEN TESTOWY DO SZPULI
// =====================================

module test_ring() {

    difference() {

        cylinder(
            d = hub_od,
            h = 5
        );

        translate([0,0,-1])
            cylinder(
                d = hub_od-2*hub_wall,
                h = 7
            );
    }
}

// =====================================
// PODGLAD ZLOZENIA
// =====================================

module assembly() {

    color("RoyalBlue")
        hub();

    color("Orange")
        shaft();

    // Podkladka zewnetrzna
    color("Silver")
        translate([0,0,bearing_z])
            washer();

    // Karton - fragment pogladowy
    color("BurlyWood",0.5)
        translate([
            0,0,
            bearing_z+washer_h
        ])
            difference() {

                translate([-40,-40,0])
                    cube([80,80,cardboard_h]);

                translate([0,0,-1])
                    cylinder(
                        d = shaft_d+2,
                        h = cardboard_h+2
                    );
            }

    // Podkladka wewnetrzna
    color("Silver")
        translate([
            0,0,
            bearing_z+washer_h+cardboard_h
        ])
            washer();

    // Czpien blokujacy
    color("Red")
        translate([
            -pin_length/2-pin_head_h,
            0,
            pin_z
        ])
            rotate([0,90,0])
                pin();
}

// =====================================
// ORIENTACJA WALU DO DRUKU
// =====================================

module shaft_print() {

    // Wal drukowany poziomo.
    // W slicerze wlaczyc podpory.

    translate([0,0,shaft_stop_d/2])
        rotate([0,90,0])
            shaft();
}

// =====================================
// WYBOR ELEMENTOW
// =====================================

if (part == "hub")
    hub();

else if (part == "shaft")
    shaft_print();

else if (part == "washer")
    washer();

else if (part == "pin")
    pin();

else if (part == "test_ring")
    test_ring();

else if (part == "assembly")
    assembly();

else if (part == "all") {

    color("RoyalBlue")
        hub();

    color("Orange")
        translate([40,0,0])
            shaft_print();

    color("Silver")
        translate([-30,65,0])
            washer();

    color("Silver")
        translate([25,65,0])
            washer();

    color("Red")
        translate([60,65,0])
            pin();
}
