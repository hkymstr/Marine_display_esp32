#!/usr/bin/env python3
"""
Waterproof enclosure for the Waveshare ESP32-S3-Touch-LCD-4.3 (marine display).
Builds STLs with signed-distance-field modelling (fogleman/sdf) + marching cubes.
The same geometry and parameters are in enclosure.scad for editing in OpenSCAD.

Coordinates: X = long side, Y = short side, origin at the centre of the screen.
Housing: z = 0 is the outside of the front face (printed face-down), +Z goes toward the back.
Cover:   z = 0 is the outside of the back cover (printed outside face-down).
"""
import sys, math
sys.path.insert(0, "sdflib")  # git clone https://github.com/fogleman/sdf sdflib
from sdf import *
import numpy as np

# ---------------------------------------------------------------- parameters (mm)
GLASS      = (106.1, 67.8)    # touch glass outline (Waveshare: 106.1 x 67.8)
GLASS_CLR  = 0.25             # clearance per side around glass + window
AA         = (95.04, 53.86)   # 4.3" 800x480 active area
AP_MARGIN  = 1.0              # aperture is active area + this per side
AP_OFFSET  = (0.0, 0.0)       # shift aperture if the active area isn't centred on the glass
WINDOW_T   = 1.0              # front protective window (polycarbonate). 0 = use touch glass as the front
MODULE_T   = 9.0              # front of touch glass to back of PCB (at the corners where the posts press)
FOAM       = 2.0              # compressed thickness of the foam pads on the pressure posts

WALL       = 3.2              # side wall
FRONT_T    = 2.5              # front face thickness
CHAMFER    = 1.5              # aperture chamfer depth on the outside
INTERIOR   = (132.0, 88.0)    # inside of the box (room for right-angle USB-C plugs and wiring)
DEPTH      = 33.0             # housing height (front face + cavity)
R_OUT      = 10.0             # outer corner radius
FLANGE     = 3.3              # inward rim at the top so the gasket groove has a land
GROOVE_IN  = 2.0              # groove starts this far in from the outer edge
GROOVE_W   = 2.6              # for 2.0 mm silicone O-ring cord, or the printed TPU gasket
GROOVE_D   = 1.5
BOSS_R     = 3.5              # M3 heat-set insert bosses
INSERT_D   = 4.1              # hole for M3 x 5.7 heat-set inserts
INSERT_L   = 7.0
COVER_T    = 5.0
LIP_H      = 3.0              # cover locating lip
GLAND_D    = 12.7             # PG7 cable gland (3-6.5 mm cable)
GLAND_XY   = (-32.0, -25.0)
USB_PILOT_D  = 16.0           # pilot ring for a waterproof USB-C bulkhead; drill to your connector's size
USB_PILOT_XY = (32.0, -25.0)
AMPS       = (38.1, 30.2)     # RAM / AMPS pattern, M4 heat-set inserts
AMPS_INSERT_D = 5.6
POST_D     = 8.0
GASKET_W, GASKET_H = 2.3, 2.0

OX, OY = INTERIOR[0] + 2 * WALL, INTERIOR[1] + 2 * WALL
PX, PY = GLASS[0] + 2 * GLASS_CLR, GLASS[1] + 2 * GLASS_CLR
AX, AY = AA[0] + 2 * AP_MARGIN, AA[1] + 2 * AP_MARGIN
BIG = 500

def rr(w, h, r):                               # rounded rectangle, radius clamped
    return rounded_rectangle(np.array((w, h), dtype=float), max(r, 0.01))

def inset(d):                                  # outer outline shrunk by d
    return rr(OX - 2 * d, OY - 2 * d, R_OUT - d)

def zspan(shape2d, z0, z1):
    return shape2d.extrude(z1 - z0).translate((0, 0, (z0 + z1) / 2))

def zbox(x0, x1, y0, y1, z0, z1):
    return box(a=(x0, y0, z0), b=(x1, y1, z1))

# screw positions: four corners (at the corner-arc centres) + middle of each long side
CORNERS = [(sx * (OX / 2 - R_OUT), sy * (OY / 2 - R_OUT)) for sx in (-1, 1) for sy in (-1, 1)]
MIDS = [(0.0, sy * (OY / 2 - 8.2)) for sy in (-1, 1)]
SCREWS = CORNERS + MIDS
POSTS = [(sx * (PX / 2 - 6), sy * (PY / 2 - 6)) for sx in (-1, 1) for sy in (-1, 1)]
AMPS_XY = [(sx * AMPS[0] / 2, sy * AMPS[1] / 2) for sx in (-1, 1) for sy in (-1, 1)]

def housing():
    body = zspan(inset(0), 0, DEPTH)
    # cavity: wide below, narrowing (45 deg) into the rim flange at the top
    top_z = DEPTH - FLANGE - 1.4
    cav = zspan(inset(WALL), FRONT_T, top_z - FLANGE)
    cav |= extrude_to(inset(WALL), inset(WALL + FLANGE), FLANGE).translate((0, 0, top_z - FLANGE / 2))
    cav |= zspan(inset(WALL + FLANGE), top_z - 0.01, DEPTH + 1)
    s = body - cav
    # corner pillars and mid-side pillars for the screws
    for (cx, cy) in CORNERS:
        x0, x1 = (cx - BOSS_R, BIG) if cx > 0 else (-BIG, cx + BOSS_R)
        y0, y1 = (cy - BOSS_R, BIG) if cy > 0 else (-BIG, cy + BOSS_R)
        s |= zbox(x0, x1, y0, y1, FRONT_T - 0.5, DEPTH) & body
    for (cx, cy) in MIDS:
        y0, y1 = (cy - BOSS_R, BIG) if cy > 0 else (-BIG, cy + BOSS_R)
        s |= zbox(cx - BOSS_R, cx + BOSS_R, y0, y1, FRONT_T - 0.5, DEPTH) & body
    # display corner locators (L-shaped, 10 mm legs) -- keep clear of the panel FPC
    LH, LT, LL = 6.0, 1.6, 10.0
    for sx in (-1, 1):
        for sy in (-1, 1):
            ex, ey = sx * PX / 2, sy * PY / 2
            xa, xb = sorted((ex, ex + sx * LT)); ya, yb = sorted((ey - sy * LL, ey + sy * LT))
            s |= zbox(xa, xb, ya, yb, FRONT_T - 0.5, FRONT_T + LH)
            xa, xb = sorted((ex - sx * LL, ex + sx * LT)); ya, yb = sorted((ey, ey + sy * LT))
            s |= zbox(xa, xb, ya, yb, FRONT_T - 0.5, FRONT_T + LH)
    # aperture with outside chamfer
    ap = rectangle((AX, AY)).translate(AP_OFFSET)
    ap_big = rectangle((AX + 2 * CHAMFER, AY + 2 * CHAMFER)).translate(AP_OFFSET)
    s -= zspan(ap, -1, FRONT_T + 1)
    s -= extrude_to(ap_big, ap, CHAMFER).translate((0, 0, CHAMFER / 2)) | zspan(ap_big, -1, 0.001)
    # gasket groove in the top face
    groove = inset(GROOVE_IN) - inset(GROOVE_IN + GROOVE_W)
    s -= zspan(groove, DEPTH - GROOVE_D, DEPTH + 1)
    # heat-set insert holes
    for (x, y) in SCREWS:
        s -= capped_cylinder((x, y, DEPTH - INSERT_L), (x, y, DEPTH + 1), INSERT_D / 2)
    return s

def cover():
    plate = zspan(inset(0), 0, COVER_T)
    s = plate
    # locating lip that drops inside the housing's top opening
    lip_o = WALL + FLANGE + 0.3
    lip = zspan(inset(lip_o) - inset(lip_o + 1.6), COVER_T - 0.01, COVER_T + LIP_H)
    c = BOSS_R + 0.6                              # clear the housing's screw pillars
    for (x, y) in CORNERS:
        x0, x1 = (x - c, BIG) if x > 0 else (-BIG, x + c)
        y0, y1 = (y - c, BIG) if y > 0 else (-BIG, y + c)
        lip -= zbox(x0, x1, y0, y1, 0, 20)
    for (x, y) in MIDS:
        y0, y1 = (y - c, BIG) if y > 0 else (-BIG, y + c)
        lip -= zbox(x - c, x + c, y0, y1, 0, 20)
    s |= lip
    # pressure posts (stick 3 mm foam on the ends)
    post_top = COVER_T + (DEPTH - FRONT_T - WINDOW_T - MODULE_T - FOAM)
    for (x, y) in POSTS:
        s |= capped_cylinder((x, y, COVER_T - 0.5), (x, y, post_top), POST_D / 2)
    # AMPS bosses with M4 inserts pressed in from the outside
    for (x, y) in AMPS_XY:
        s |= capped_cylinder((x, y, COVER_T - 0.5), (x, y, COVER_T + 6), 4.5)
    for (x, y) in AMPS_XY:
        s -= capped_cylinder((x, y, -1), (x, y, COVER_T + 4), AMPS_INSERT_D / 2)
    # screw holes with counterbores on the outside
    for (x, y) in SCREWS:
        s -= capped_cylinder((x, y, -1), (x, y, 30), 1.7)
        s -= capped_cylinder((x, y, -1), (x, y, 3.0), 3.25)
    # cable gland hole and USB-C bulkhead pilot ring (1 mm deep groove on the inside)
    gx, gy = GLAND_XY
    s -= capped_cylinder((gx, gy, -1), (gx, gy, 30), GLAND_D / 2)
    ux, uy = USB_PILOT_XY
    s -= capped_cylinder((ux, uy, COVER_T - 1), (ux, uy, COVER_T + 1), USB_PILOT_D / 2) - \
         capped_cylinder((ux, uy, 0), (ux, uy, 30), USB_PILOT_D / 2 - 0.8)
    s -= capped_cylinder((ux, uy, -1), (ux, uy, 30), 1.0)   # 2 mm centre mark, through
    return s

def gasket():
    ring = inset(GROOVE_IN + (GROOVE_W - GASKET_W) / 2) - inset(GROOVE_IN + (GROOVE_W + GASKET_W) / 2)
    return zspan(ring, 0, GASKET_H)

if __name__ == "__main__":
    which = sys.argv[1:] or ["housing", "cover", "gasket"]
    step = {"housing": 0.3, "cover": 0.3, "gasket": 0.15}
    for w in which:
        f = {"housing": housing, "cover": cover, "gasket": gasket}[w]()
        f.save(f"{w}.stl", step=step[w], verbose=False)
        print("wrote", w)
