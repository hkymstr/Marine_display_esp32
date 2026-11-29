#!/usr/bin/env python3
"""
Waterproof enclosure for the Waveshare ESP32-S3-Touch-LCD-4.3 (marine display):
one display, or two side by side / stacked, plus a sun visor.

Builds STLs with signed-distance-field modelling (fogleman/sdf) + marching cubes.
The same geometry and parameters are in enclosure.scad for editing in OpenSCAD.

  python3 build_enclosure.py                         # single: housing cover gasket visor
  python3 build_enclosure.py --layout side           # two displays side by side
  python3 build_enclosure.py --layout stacked visor  # two displays stacked, visor only

Coordinates: X = horizontal, Y = vertical (+Y = top of the screen), origin at the centre.
Housing: z = 0 is the outside of the front face (printed face-down), +Z toward the back.
Cover:   z = 0 is the outside of the back cover (printed outside face-down).
Visor:   output in print orientation (rear tabs down).
"""
import sys, math, argparse
sys.path.insert(0, "sdflib")                # git clone https://github.com/fogleman/sdf sdflib
from sdf import *
import numpy as np

# ---------------------------------------------------------------- parameters (mm)
GLASS      = (106.1, 67.8)    # touch glass outline (Waveshare: 106.1 x 67.8)
GLASS_CLR  = 0.25             # clearance per side around glass + window
AA         = (95.04, 53.86)   # 4.3" 800x480 active area
AP_MARGIN  = 1.0              # aperture is active area + this per side
AP_OFFSET  = (0.0, 0.0)       # shift aperture if the active area isn't centred on the glass
WINDOW_T   = 1.0              # front window (+ OCA if bonded). 0 = touch glass is the front
MODULE_T   = 9.0              # front of touch glass to back of PCB (where the posts press)
FOAM       = 2.0              # compressed thickness of the foam pads on the pressure posts
GAP        = 14.0             # glass-to-glass gap between two displays

WALL       = 3.2
FRONT_T    = 2.5
CHAMFER    = 1.5
DEPTH      = 33.0
R_OUT      = 10.0
FLANGE     = 3.3
GROOVE_IN  = 2.0
GROOVE_W   = 2.6              # 2.0 mm silicone O-ring cord, or the printed TPU gasket
GROOVE_D   = 1.5
BOSS_R     = 3.5
INSERT_D   = 4.1              # M3 x 5.7 heat-set inserts
INSERT_L   = 7.0
SCREW_MAX_SPACING = 100.0     # extra screws along long edges so the cover can't bow
COVER_T    = 5.0
LIP_H      = 3.0
GLAND_D    = 12.7             # PG7
USB_PILOT_D = 16.0            # pilot ring for a waterproof USB-C bulkhead; drill to suit
AMPS       = (38.1, 30.2)     # RAM / AMPS pattern, M4 inserts from outside
AMPS_INSERT_D = 5.6
POST_D     = 8.0
GASKET_W, GASKET_H = 2.3, 2.0

VISOR_CLR  = 0.4              # visor sleeve clearance around the housing
VISOR_T    = 2.4              # visor wall
VISOR_TAB_T = 3.0             # rear tabs, clamped by the four corner cover screws
VISOR_TAB  = 17.0             # tab size from the corner

# Display boards. outline = the module's largest front outline (glass or PCB, whichever is
# bigger) that the corner locators hold; end = room left beyond each end of a display.
BOARDS = {
    # ESP32-S3-Touch-LCD-4.3: touch glass 106.1 x 67.8; USB-C power, so room for right-angle plugs
    "4.3":  {"outline": (106.1, 67.8), "end_single": 12.7, "end_side": 9.9, "module_t": 9.0},
    # ESP32-S3-Touch-LCD-4.3B: 112.4 x 75.1 (Waveshare). 12 V and CAN on the back terminal
    # block, so no plugs at the ends. MEASURE: module_t (glass front to PCB back) and whether
    # the active area is centred on that outline (AP_OFFSET).
    "4.3B": {"outline": (112.4, 75.1), "end_single": 4.0, "end_side": 4.0, "module_t": 9.0},
    # ESP32-S3-Touch-LCD-5B: 127.7 x 87.45 (Waveshare), 5" 1024 x 600, 7-36 V + CAN on terminals.
    # MEASURE: module_t, and the active area (aa) and whether it is centred (AP_OFFSET).
    "5B":   {"outline": (127.7, 87.45), "end_single": 4.0, "end_side": 4.0, "module_t": 9.0,
             "aa": (108.0, 64.8)},
}
BOARD = "4.3"

def set_board(name):
    global BOARD, GLASS, PX, PY, MODULE_T, AA, AX, AY
    BOARD = name
    b = BOARDS[name]
    GLASS = b["outline"]
    MODULE_T = b["module_t"]
    AA = b.get("aa", (95.04, 53.86))            # 4.3" 800x480 active area by default
    PX, PY = GLASS[0] + 2 * GLASS_CLR, GLASS[1] + 2 * GLASS_CLR
    AX, AY = AA[0] + 2 * AP_MARGIN, AA[1] + 2 * AP_MARGIN

PX, PY = GLASS[0] + 2 * GLASS_CLR, GLASS[1] + 2 * GLASS_CLR
AX, AY = AA[0] + 2 * AP_MARGIN, AA[1] + 2 * AP_MARGIN
BIG = 500

def configure(layout):
    """Sets the layout-dependent globals."""
    global LAYOUT, CENTERS, INTERIOR, OX, OY, CORNERS, EDGES, SCREWS, POSTS, AMPS_XY
    global GLAND_XY, USB_XY, HOOD_D
    LAYOUT = layout
    if layout == "single":
        CENTERS = [(0.0, 0.0)]
        INTERIOR = (PX + 2 * BOARDS[BOARD]["end_single"], PY + 2 * 9.9)
        GLAND_XY = (-32.0, -25.0); USB_XY = [(32.0, -25.0)]; HOOD_D = 40.0
    elif layout == "side":
        dx = PX / 2 + GAP / 2
        CENTERS = [(-dx, 0.0), (dx, 0.0)]
        INTERIOR = (2 * PX + GAP + 2 * BOARDS[BOARD]["end_side"], PY + 2 * 9.9)   # <= 254 mm: 256 mm bed
        GLAND_XY = (0.0, -20.0); USB_XY = [(-dx - 32.0, -25.0), (dx + 32.0, -25.0)]; HOOD_D = 40.0
    elif layout == "stacked":
        dy = PY / 2 + GAP / 2
        CENTERS = [(0.0, dy), (0.0, -dy)]
        INTERIOR = (132.0, 2 * PY + GAP + 2 * 9.9)       # same edge margin as single: clears the screw pillars
        GLAND_XY = (-32.0, -dy - 25.0); USB_XY = [(32.0, dy + 25.0), (32.0, -dy - 25.0)]; HOOD_D = 60.0
    else:
        raise SystemExit("layout must be single, side or stacked")
    OX, OY = INTERIOR[0] + 2 * WALL, INTERIOR[1] + 2 * WALL
    CORNERS = [(sx * (OX / 2 - R_OUT), sy * (OY / 2 - R_OUT)) for sx in (-1, 1) for sy in (-1, 1)]
    # extra screws along the edges: (x, y, axis the pillar runs toward the wall)
    EDGES = []
    lx, ly = OX - 2 * R_OUT, OY - 2 * R_OUT
    nx, ny = math.ceil(lx / SCREW_MAX_SPACING) - 1, math.ceil(ly / SCREW_MAX_SPACING) - 1
    for i in range(1, nx + 1):
        x = -lx / 2 + lx * i / (nx + 1)
        EDGES += [(x, OY / 2 - 8.2, "y"), (x, -(OY / 2 - 8.2), "y")]
    for j in range(1, ny + 1):
        y = -ly / 2 + ly * j / (ny + 1)
        EDGES += [(OX / 2 - 8.2, y, "x"), (-(OX / 2 - 8.2), y, "x")]
    SCREWS = CORNERS + [(x, y) for x, y, _ in EDGES]
    POSTS = [(cx + sx * (PX / 2 - 6), cy + sy * (PY / 2 - 6))
             for cx, cy in CENTERS for sx in (-1, 1) for sy in (-1, 1)]
    AMPS_XY = [(sx * AMPS[0] / 2, sy * AMPS[1] / 2) for sx in (-1, 1) for sy in (-1, 1)]

configure("single")

def rr(w, h, r):
    return rounded_rectangle(np.array((w, h), dtype=float), max(r, 0.01))

def inset(d):                                  # outer outline offset inward by d (negative = outward)
    return rr(OX - 2 * d, OY - 2 * d, R_OUT - d)

def zspan(shape2d, z0, z1):
    return shape2d.extrude(z1 - z0).translate((0, 0, (z0 + z1) / 2))

def zbox(x0, x1, y0, y1, z0, z1):
    return box(a=(x0, y0, z0), b=(x1, y1, z1))

def corner_region(c, r, z0, z1):               # from the boss edge out to the corner
    cx, cy = c
    x0, x1 = (cx - r, BIG) if cx > 0 else (-BIG, cx + r)
    y0, y1 = (cy - r, BIG) if cy > 0 else (-BIG, cy + r)
    return zbox(x0, x1, y0, y1, z0, z1)

def edge_region(e, r, z0, z1):                 # from the boss edge out to the wall
    x, y, axis = e
    if axis == "y":
        y0, y1 = (y - r, BIG) if y > 0 else (-BIG, y + r)
        return zbox(x - r, x + r, y0, y1, z0, z1)
    x0, x1 = (x - r, BIG) if x > 0 else (-BIG, x + r)
    return zbox(x0, x1, y - r, y + r, z0, z1)

def housing():
    body = zspan(inset(0), 0, DEPTH)
    top_z = DEPTH - FLANGE - 1.4
    cav = zspan(inset(WALL), FRONT_T, top_z - FLANGE)
    cav |= extrude_to(inset(WALL), inset(WALL + FLANGE), FLANGE).translate((0, 0, top_z - FLANGE / 2))
    cav |= zspan(inset(WALL + FLANGE), top_z - 0.01, DEPTH + 1)
    s = body - cav
    for c in CORNERS:
        s |= corner_region(c, BOSS_R, FRONT_T - 0.5, DEPTH) & body
    for e in EDGES:
        s |= edge_region(e, BOSS_R, FRONT_T - 0.5, DEPTH) & body
    LH, LT, LL = 6.0, 1.6, 10.0                 # L-shaped corner locators per display
    for (cx, cy) in CENTERS:
        for sx in (-1, 1):
            for sy in (-1, 1):
                ex, ey = cx + sx * PX / 2, cy + sy * PY / 2
                xa, xb = sorted((ex, ex + sx * LT)); ya, yb = sorted((ey - sy * LL, ey + sy * LT))
                s |= zbox(xa, xb, ya, yb, FRONT_T - 0.5, FRONT_T + LH)
                xa, xb = sorted((ex - sx * LL, ex + sx * LT)); ya, yb = sorted((ey, ey + sy * LT))
                s |= zbox(xa, xb, ya, yb, FRONT_T - 0.5, FRONT_T + LH)
    for (cx, cy) in CENTERS:                   # apertures with outside chamfer
        o = (cx + AP_OFFSET[0], cy + AP_OFFSET[1])
        ap = rectangle((AX, AY)).translate(o)
        ap_big = rectangle((AX + 2 * CHAMFER, AY + 2 * CHAMFER)).translate(o)
        s -= zspan(ap, -1, FRONT_T + 1)
        s -= extrude_to(ap_big, ap, CHAMFER).translate((0, 0, CHAMFER / 2)) | zspan(ap_big, -1, 0.001)
    groove = inset(GROOVE_IN) - inset(GROOVE_IN + GROOVE_W)
    s -= zspan(groove, DEPTH - GROOVE_D, DEPTH + 1)
    for (x, y) in SCREWS:
        s -= capped_cylinder((x, y, DEPTH - INSERT_L), (x, y, DEPTH + 1), INSERT_D / 2)
    return s

def cover():
    s = zspan(inset(0), 0, COVER_T)
    lip_o = WALL + FLANGE + 0.3
    lip = zspan(inset(lip_o) - inset(lip_o + 1.6), COVER_T - 0.01, COVER_T + LIP_H)
    for c in CORNERS:
        lip -= corner_region(c, BOSS_R + 0.6, 0, 20)
    for e in EDGES:
        lip -= edge_region(e, BOSS_R + 0.6, 0, 20)
    s |= lip
    post_top = COVER_T + (DEPTH - FRONT_T - WINDOW_T - MODULE_T - FOAM)
    for (x, y) in POSTS:
        s |= capped_cylinder((x, y, COVER_T - 0.5), (x, y, post_top), POST_D / 2)
    for (x, y) in AMPS_XY:
        s |= capped_cylinder((x, y, COVER_T - 0.5), (x, y, COVER_T + 6), 4.5)
    for (x, y) in AMPS_XY:
        s -= capped_cylinder((x, y, -1), (x, y, COVER_T + 4), AMPS_INSERT_D / 2)
    for (x, y) in SCREWS:
        s -= capped_cylinder((x, y, -1), (x, y, 30), 1.7)
        s -= capped_cylinder((x, y, -1), (x, y, 3.0), 3.25)
    gx, gy = GLAND_XY
    s -= capped_cylinder((gx, gy, -1), (gx, gy, 30), GLAND_D / 2)
    for (ux, uy) in USB_XY:
        s -= capped_cylinder((ux, uy, COVER_T - 1), (ux, uy, COVER_T + 1), USB_PILOT_D / 2) - \
             capped_cylinder((ux, uy, 0), (ux, uy, 30), USB_PILOT_D / 2 - 0.8)
        s -= capped_cylinder((ux, uy, -1), (ux, uy, 30), 1.0)
    return s

def gasket():
    ring = inset(GROOVE_IN + (GROOVE_W - GASKET_W) / 2) - inset(GROOVE_IN + (GROOVE_W + GASKET_W) / 2)
    return zspan(ring, 0, GASKET_H)

def visor(print_orientation=True):
    """Sun visor: a sleeve over the housing + cover, a hood that is HOOD_D deep at the top and
    tapers to nothing at the bottom, and four rear tabs held by the corner cover screws."""
    back = DEPTH + COVER_T                      # outside of the back cover, housing coordinates
    o_in, o_out = -VISOR_CLR, -(VISOR_CLR + VISOR_T)
    OYv = OY + 2 * (VISOR_CLR + VISOR_T)
    sleeve = zspan(inset(o_out) - inset(o_in), -HOOD_D - 1, back)
    k = HOOD_D / OYv                            # keep z >= -k * (y + OYv/2)
    sleeve &= plane((0, k, 1), (0, -OYv / 2, 0))
    tabs = None
    for (cx, cy) in CORNERS:
        x0, x1 = (cx - (VISOR_TAB - R_OUT), BIG) if cx > 0 else (-BIG, cx + (VISOR_TAB - R_OUT))
        y0, y1 = (cy - (VISOR_TAB - R_OUT), BIG) if cy > 0 else (-BIG, cy + (VISOR_TAB - R_OUT))
        t = zbox(x0, x1, y0, y1, back - 0.01, back + VISOR_TAB_T)
        tabs = t if tabs is None else tabs | t
    tabs &= zspan(inset(o_out), back - 1, back + VISOR_TAB_T + 1)
    s = sleeve | tabs
    for (x, y) in CORNERS:
        s -= capped_cylinder((x, y, back - 1), (x, y, back + VISOR_TAB_T + 1), 1.7)
    if print_orientation:                       # tabs on the bed, hood pointing up
        s = s.rotate(math.pi, X).translate((0, 0, back + VISOR_TAB_T))
    return s

PARTS = {"housing": housing, "cover": cover, "gasket": gasket, "visor": visor}

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--layout", default="single", choices=["single", "side", "stacked"])
    ap.add_argument("--step", type=float, default=0.3)
    ap.add_argument("parts", nargs="*", default=list(PARTS))
    a = ap.parse_args()
    configure(a.layout)
    prefix = {"single": "", "side": "dual_side_", "stacked": "dual_stacked_"}[a.layout]
    for w in a.parts:
        step = a.step / 2 if w == "gasket" else a.step
        PARTS[w]().save(f"{prefix}{w}.stl", step=step, verbose=False)
        print(f"wrote {prefix}{w}.stl  ({OX:.1f} x {OY:.1f} mm outside)")
