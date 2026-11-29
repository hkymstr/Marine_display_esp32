// Waterproof enclosure for the Waveshare ESP32-S3-Touch-LCD-4.3 (marine instrument display)
// Parametric OpenSCAD source. Same geometry as the STLs in this folder (built by build_enclosure.py).
//
// Parts (set PART below, then F6 + Export STL):
//   "housing" - front bezel + box, printed front face DOWN
//   "cover"   - back cover, printed outside face DOWN
//   "gasket"  - TPU gasket for the rim groove (or use 2.0 mm silicone O-ring cord instead)
//   "all"     - exploded preview
//
// X = long side, Y = short side, origin at the centre of the screen.
// Housing: z = 0 is the outside of the front face, +Z toward the back.

PART = "all";

/* [Display] */
GLASS      = [106.1, 67.8];   // touch-glass outline (Waveshare: 106.1 x 67.8 mm)
GLASS_CLR  = 0.25;            // clearance per side around glass + window
AA         = [95.04, 53.86];  // 4.3" 800x480 active area
AP_MARGIN  = 1.0;             // aperture = active area + this per side
AP_OFFSET  = [0, 0];          // shift if the active area isn't centred on the glass (measure yours)
WINDOW_T   = 1.0;             // front window (polycarbonate or glass, + OCA if bonded). 0 = no window
MODULE_T   = 9.0;             // front of touch glass to back of PCB where the posts press (measure)
FOAM       = 2.0;             // compressed foam pad thickness on the pressure posts

/* [Box] */
WALL       = 3.2;
FRONT_T    = 2.5;
CHAMFER    = 1.5;             // aperture chamfer on the outside
INTERIOR   = [132, 88];       // inside of the box: room for right-angle USB-C plugs + wiring
DEPTH      = 33;              // housing height
R_OUT      = 10;              // outer corner radius
FLANGE     = 3.3;             // inward rim at the top, gives the gasket groove a land
GROOVE_IN  = 2.0;             // groove starts this far in from the outer edge
GROOVE_W   = 2.6;             // fits 2.0 mm O-ring cord or the printed TPU gasket
GROOVE_D   = 1.5;
BOSS_R     = 3.5;
INSERT_D   = 4.1;             // M3 heat-set insert hole
INSERT_L   = 7;

/* [Cover] */
COVER_T    = 5;
LIP_H      = 3;
GLAND_D    = 12.7;            // PG7 cable gland
GLAND_XY   = [-32, -25];
USB_PILOT_D  = 16;            // pilot ring for a waterproof USB-C bulkhead; drill to suit
USB_PILOT_XY = [32, -25];
AMPS       = [38.1, 30.2];    // RAM/AMPS pattern, M4 heat-set inserts from outside
AMPS_INSERT_D = 5.6;
POST_D     = 8;
GASKET_W   = 2.3;
GASKET_H   = 2.0;

$fn = 64;
OX = INTERIOR[0] + 2 * WALL;  OY = INTERIOR[1] + 2 * WALL;
PX = GLASS[0] + 2 * GLASS_CLR; PY = GLASS[1] + 2 * GLASS_CLR;
AX = AA[0] + 2 * AP_MARGIN;   AY = AA[1] + 2 * AP_MARGIN;
BIG = 500;

CORNERS = [for (sx = [-1, 1], sy = [-1, 1]) [sx * (OX / 2 - R_OUT), sy * (OY / 2 - R_OUT)]];
MIDS    = [for (sy = [-1, 1]) [0, sy * (OY / 2 - 8.2)]];
SCREWS  = concat(CORNERS, MIDS);
POSTS   = [for (sx = [-1, 1], sy = [-1, 1]) [sx * (PX / 2 - 6), sy * (PY / 2 - 6)]];
AMPS_XY = [for (sx = [-1, 1], sy = [-1, 1]) [sx * AMPS[0] / 2, sy * AMPS[1] / 2]];

module rr(w, h, r) { r2 = max(r, 0.01); offset(r = r2) square([w - 2 * r2, h - 2 * r2], center = true); }
module inset2d(d) { rr(OX - 2 * d, OY - 2 * d, R_OUT - d); }
module zspan(z0, z1) { translate([0, 0, z0]) linear_extrude(z1 - z0) children(); }
module zbox(x0, x1, y0, y1, z0, z1) { translate([x0, y0, z0]) cube([x1 - x0, y1 - y0, z1 - z0]); }
// corner region (toward the outside) starting at boss edge
module corner_region(c, r, z0, z1) {
  x0 = c[0] > 0 ? c[0] - r : -BIG; x1 = c[0] > 0 ? BIG : c[0] + r;
  y0 = c[1] > 0 ? c[1] - r : -BIG; y1 = c[1] > 0 ? BIG : c[1] + r;
  zbox(x0, x1, y0, y1, z0, z1);
}
module mid_region(c, r, z0, z1) {
  y0 = c[1] > 0 ? c[1] - r : -BIG; y1 = c[1] > 0 ? BIG : c[1] + r;
  zbox(c[0] - r, c[0] + r, y0, y1, z0, z1);
}

module housing() {
  top_z = DEPTH - FLANGE - 1.4;
  difference() {
    union() {
      difference() {
        zspan(0, DEPTH) inset2d(0);
        // cavity, narrowing at 45 deg into the rim flange
        zspan(FRONT_T, top_z - FLANGE) inset2d(WALL);
        hull() {
          zspan(top_z - FLANGE, top_z - FLANGE + 0.01) inset2d(WALL);
          zspan(top_z - 0.01, top_z) inset2d(WALL + FLANGE);
        }
        zspan(top_z - 0.01, DEPTH + 1) inset2d(WALL + FLANGE);
      }
      // screw pillars
      intersection() {
        zspan(0, DEPTH) inset2d(0);
        union() {
          for (c = CORNERS) corner_region(c, BOSS_R, FRONT_T - 0.5, DEPTH);
          for (c = MIDS) mid_region(c, BOSS_R, FRONT_T - 0.5, DEPTH);
        }
      }
      // display corner locators (L-shaped, 10 mm legs)
      LH = 6; LT = 1.6; LL = 10;
      for (sx = [-1, 1], sy = [-1, 1]) {
        ex = sx * PX / 2; ey = sy * PY / 2;
        zbox(min(ex, ex + sx * LT), max(ex, ex + sx * LT),
             min(ey - sy * LL, ey + sy * LT), max(ey - sy * LL, ey + sy * LT), FRONT_T - 0.5, FRONT_T + LH);
        zbox(min(ex - sx * LL, ex + sx * LT), max(ex - sx * LL, ex + sx * LT),
             min(ey, ey + sy * LT), max(ey, ey + sy * LT), FRONT_T - 0.5, FRONT_T + LH);
      }
    }
    // aperture + outside chamfer
    translate([AP_OFFSET[0], AP_OFFSET[1], 0]) {
      zspan(-1, FRONT_T + 1) square([AX, AY], center = true);
      hull() {
        zspan(-1, 0) square([AX + 2 * CHAMFER, AY + 2 * CHAMFER], center = true);
        zspan(CHAMFER - 0.01, CHAMFER) square([AX, AY], center = true);
      }
    }
    // gasket groove
    zspan(DEPTH - GROOVE_D, DEPTH + 1) difference() { inset2d(GROOVE_IN); inset2d(GROOVE_IN + GROOVE_W); }
    // M3 heat-set insert holes
    for (s = SCREWS) translate([s[0], s[1], DEPTH - INSERT_L]) cylinder(d = INSERT_D, h = INSERT_L + 1);
  }
}

module cover() {
  lip_o = WALL + FLANGE + 0.3;
  post_top = COVER_T + (DEPTH - FRONT_T - WINDOW_T - MODULE_T - FOAM);
  difference() {
    union() {
      zspan(0, COVER_T) inset2d(0);
      // locating lip, cut clear of the housing's screw pillars
      difference() {
        zspan(COVER_T - 0.01, COVER_T + LIP_H) difference() { inset2d(lip_o); inset2d(lip_o + 1.6); }
        for (c = CORNERS) corner_region(c, BOSS_R + 0.6, 0, 20);
        for (c = MIDS) mid_region(c, BOSS_R + 0.6, 0, 20);
      }
      for (p = POSTS) translate([p[0], p[1], COVER_T - 0.5]) cylinder(d = POST_D, h = post_top - COVER_T + 0.5);
      for (a = AMPS_XY) translate([a[0], a[1], COVER_T - 0.5]) cylinder(r = 4.5, h = 6.5);
    }
    for (a = AMPS_XY) translate([a[0], a[1], -1]) cylinder(d = AMPS_INSERT_D, h = COVER_T + 5);
    for (s = SCREWS) translate([s[0], s[1], -1]) { cylinder(d = 3.4, h = 40); cylinder(d = 6.5, h = 4); }
    translate([GLAND_XY[0], GLAND_XY[1], -1]) cylinder(d = GLAND_D, h = 40);
    translate([USB_PILOT_XY[0], USB_PILOT_XY[1], 0]) {
      translate([0, 0, COVER_T - 1]) difference() { cylinder(d = USB_PILOT_D, h = 2); translate([0, 0, -1]) cylinder(d = USB_PILOT_D - 1.6, h = 4); }
      translate([0, 0, -1]) cylinder(d = 2, h = 40);
    }
  }
}

module gasket() {
  zspan(0, GASKET_H) difference() {
    inset2d(GROOVE_IN + (GROOVE_W - GASKET_W) / 2);
    inset2d(GROOVE_IN + (GROOVE_W + GASKET_W) / 2);
  }
}

if (PART == "housing") housing();
else if (PART == "cover") cover();
else if (PART == "gasket") gasket();
else {
  color("gray") housing();
  color("black") translate([0, 0, DEPTH + 14]) gasket();
  color("gray") translate([0, 0, DEPTH + 30 + COVER_T]) mirror([0, 0, 1]) cover();
  color("royalblue", 0.6) translate([0, 0, FRONT_T - 26]) linear_extrude(WINDOW_T + MODULE_T) square(GLASS, center = true);
}
