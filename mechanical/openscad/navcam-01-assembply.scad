// ARTURION-X1 NAVCAM-01 MAST -- mm -- OpenSCAD 2021+
//
// The camera mast, and nothing else yet: this file exists so the facts about it
// live somewhere in the repository instead of in a conversation.
//
// WHAT THE CAMERA SITS IN
//   A printed case published on Printables, "Xiao Sense case, Seeed Studio
//   ESP32S3 Sense with bracket":
//     https://www.printables.com/model/905838-xiao-sense-case-seeed-studio-esp32s3-sense-with-br/files
//   It is printed as published and no third-party model files are copied into this
//   repository, so the licence on that page stays the licence of the case. If it
//   ever has to be changed, the derived model belongs here with a note saying what
//   came from where - and it inherits the original licence, whatever that is when
//   somebody reads it.
//
// WHERE IT SITS
//   Behind the arm, on a mast, above the rear of the deck, high enough that the
//   lens looks over the arm and not into its back. Pan and tilt are PCA9685
//   channels 4 and 5, ramped and held like the arm joints.
//
// WHAT IS UNDER ALL OF IT
//   A plywood chassis, 400 x 300 x 6 mm (30 x 40 cm) - the blank the whole rover is
//   built on. That is measured, and the plate below draws exactly it.
//
// WHAT IS NOT KNOWN YET -- do not let these turn into numbers by accident
//   mast_h      how tall the mast is. "Higher than the arm" until somebody parks the
//               arm at its top pose and measures the difference.
//   mast_d      the tube's outside diameter, or the profile of whatever replaces the
//               tube. Nothing has been bought or printed for this.
//   mast_x/y    where the base sits on the deck. Behind the arm, in front of the
//               rear edge, is as precise as this gets today.
//   plate_bolts how the mast is fixed to the deck: M3 through the plywood, a printed
//               foot, or a bracket. Also open.
//
// So the only solid here is the deck. The mast is drawn only when someone sets
// mast_h and mast_d from a real measurement, which is why they start at zero: a
// plausible-looking default is exactly the guess this project keeps writing down.

/* [Deck -- measured] */
deck_w = 400;   // the plywood blank, front to back
deck_d = 300;   // across
deck_t = 6;

/* [Mast -- leave at 0 until measured] */
mast_h = 0;     // e.g. 120 after measuring from the deck to the camera base
mast_d = 0;     // e.g. 12 for a 12 mm dowel, or the width of a printed mast
mast_x = 260;   // where the mast stands, from the front edge -- a placeholder
mast_y = deck_d / 2;

/* [View] */
show_deck = true;
show_mast = true;

$fn = 64;

module deck() {
  color([0.82, 0.70, 0.45])
    cube([deck_w, deck_d, deck_t]);
}

// A mast of this shape is an illustration of the idea, not a design: a cylinder
// standing on the deck. It says nothing about how the camera case attaches to it,
// because that depends on which bracket was printed.
module mast() {
  if (mast_h > 0 && mast_d > 0)
    color([0.55, 0.55, 0.58])
      translate([mast_x, mast_y, deck_t])
        cylinder(h = mast_h, d = mast_d);
}

if (show_deck) deck();
if (show_mast) mast();
