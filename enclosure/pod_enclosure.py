#!/usr/bin/env python3
"""
NavPod-style enclosure for two Waveshare ESP32-S3-Touch-LCD-4.3 displays (or one, or stacked):

  housing      front face + short box: windows, display pockets, gasket groove, screw pillars,
               snap groove for the front cover, two thumbscrew bosses for the visor
  back         deep contoured back shell (curved edges rolling into a 45-degree slope),
               screws recessed into the curved surface, pressure posts, PG7 gland, USB-C pilots,
               M5 bracket-mount insert pattern (140 x 40 mm)
  gasket       TPU gasket (or 2.0 mm silicone O-ring cord)
  front_cover  snap-on cover for the screens when not in use
  visor        sun hood; slides on from the front, held by two M3 thumbscrews

  python3 pod_enclosure.py                       # side-by-side, all parts
  python3 pod_enclosure.py --layout single back  # one display, back shell only

Shares parameters and the housing geometry with build_enclosure.py.
"""
import sys, math, argparse
sys.path.insert(0, ".")
import build_enclosure as E
from build_enclosure import (inset, zspan, zbox, corner_region, edge_region, BIG)
from sdf import *
import numpy as np

# ---------------------------------------------------------------- pod parameters (mm)
HOUSING_DEPTH = 18.0     # front box (front face + cavity); the back shell adds the rest
CAP_H     = 22.0         # back shell height from the joint to the back face
CAP_R     = 20.0         # radius of the rolled edge before it becomes a 45-degree slope
CAP_WALL  = 3.2
BACK_T    = 4.0          # back face thickness
RING_H    = 6.0          # solid ring at the joint (screw seats, gasket land)
HEAD_D    = 6.5          # counterbore for M3 socket heads
SEAT_Z    = 6.0          # head seat height above the joint (screw length = SEAT_Z + insert)
COVER_GAP = 0.3          # front cover skirt clearance
COVER_WALL = 2.0
COVER_PLATE = 2.4
SKIRT     = 7.0          # front cover skirt depth along the housing
SNAP_Z    = 5.5          # snap groove height on the housing (from the front face)
SNAP_D    = 0.6          # groove depth (rib on the cover is 0.5)
VISOR_GAP = COVER_GAP + COVER_WALL + 0.5   # visor clears the front cover skirt
VISOR_WALL = 2.4
BUMP_R    = 5.0          # visor thumbscrew bosses on the housing ends
BUMP_Z    = 12.5
BUMP_INSERT_D, BUMP_INSERT_L = 4.1, 3.4    # M3 x 3 heat-set insert, blind (wall stays sealed)
PAD_T     = 3.0          # internal pad behind the end wall for the insert
BED       = 256.0        # printer bed size the parts are checked against
N2K_D     = 15.5         # NMEA 2000 M12 panel connector hole (PG9 thread). Step-drill to 16.2 for M16 x 1.5
MOUNT_PATTERN = (140.0, 40.0)   # bracket mounting pattern on the back (M5 heat-set inserts, blind)
MOUNT_INSERT_D, MOUNT_INSERT_L = 6.4, 10.0   # M5 x 10 heat-set insert (OD ~7 mm)
MOUNT_PATTERN_SINGLE = (100.0, 50.0)          # single display: 4x M5 on 100 x 50 mm
MOUNT_BOSS_R = 6.5
AUX_PATTERN = (40.0, 25.0)  # inside the back: 4x M2.5 bosses per display for an add-on board
AUX_CENTER_X = 38.0         # (buck converter, isolator, etc.); fits a board up to ~48 x 33 mm
AUX_H     = 6.0             # boss height above the inside of the back face
AUX_INSERT_D, AUX_INSERT_L = 3.6, 5.0   # M2.5 heat-set inserts (or 2.2 mm for self-tappers)

def profile(n=0.5):
    """Outer back-shell profile: list of (z, inset) from the joint (z=0) to CAP_H."""
    pts = []
    z45 = CAP_R * math.sin(math.radians(45))
    d45 = CAP_R * (1 - math.cos(math.radians(45)))
    z = 0.0
    while z < CAP_H - 1e-6:
        pts.append(z); z += n
    pts.append(CAP_H)
    out = []
    for z in pts:
        if z <= z45:
            th = math.asin(z / CAP_R); d = CAP_R * (1 - math.cos(th)); slope = math.tan(th)
        else:
            d = d45 + (z - z45); slope = 1.0
        out.append((z, d, slope))
    return out

def stack(levels):
    """Solid from a list of (z, inset) levels, using linear lofts between them."""
    s = None
    for (z0, d0), (z1, d1) in zip(levels, levels[1:]):
        e = 0.02                                  # overlap so segments don't just touch
        seg = extrude_to(inset(d0), inset(d1), z1 - z0 + 2 * e).translate((0, 0, (z0 + z1) / 2))
        s = seg if s is None else s | seg
    return s

def screw_regions(r, z0, z1):
    s = None
    for c in E.CORNERS:
        t = corner_region(c, r, z0, z1); s = t if s is None else s | t
    for e in E.EDGES:
        s |= edge_region(e, r, z0, z1)
    return s

def mount_positions():
    mx, my = MOUNT_PATTERN
    if E.LAYOUT == "stacked":
        mx, my = my, mx                        # tall box: rotate the pattern
    elif E.LAYOUT == "single":
        mx, my = MOUNT_PATTERN_SINGLE          # narrower back face
    return [(sx * mx / 2, sy * my / 2) for sx in (-1, 1) for sy in (-1, 1)]

def aux_positions():
    ax, ay = AUX_PATTERN
    if E.LAYOUT == "side":
        centers = [(-AUX_CENTER_X, 2.0), (AUX_CENTER_X, 2.0)]
    elif E.LAYOUT == "single":
        centers = [(0.0, 2.0)]
    else:
        centers = [(0.0, c[1]) for c in E.CENTERS]
    return [(cx + sx * ax / 2, cy + sy * ay / 2) for cx, cy in centers for sx in (-1, 1) for sy in (-1, 1)]

def bump_positions():
    return [(sx * E.OX / 2, 0.0) for sx in (-1, 1)]

def housing():
    E.DEPTH = HOUSING_DEPTH
    s = E.housing()
    body = zspan(inset(0), 0, HOUSING_DEPTH)
    # snap groove for the front cover: 45-degree V all the way round
    g = SNAP_D
    v = extrude_to(inset(0), inset(g), g + 0.02).translate((0, 0, SNAP_Z - g / 2)) | \
        extrude_to(inset(g), inset(0), g + 0.02).translate((0, 0, SNAP_Z + g / 2))
    s -= zspan(inset(-1), SNAP_Z - g, SNAP_Z + g) - v
    # visor thumbscrew points on the two ends: internal pads, blind M3 x 3 inserts from outside.
    # The outside stays flush (fits a 256 mm bed) and the wall is never pierced.
    for (x, y) in bump_positions():
        sx = 1 if x > 0 else -1
        s |= capped_cylinder((x - sx * (E.WALL + PAD_T), y, BUMP_Z), (x - sx * 0.5, y, BUMP_Z), BUMP_R)
        s -= capped_cylinder((x - sx * BUMP_INSERT_L, y, BUMP_Z), (x + sx * 1, y, BUMP_Z), BUMP_INSERT_D / 2)
    return s

def back():
    """Back shell. z = 0 is the joint face, +Z toward the back. Output flipped: back face down."""
    prof = profile()
    outer = stack([(z, d) for z, d, _ in prof])
    # cavity: profile offset inward by the wall (measured normal to the slope), opened up
    # to the housing's top opening at the joint with a 45-degree ledge (printable)
    lip_o = E.WALL + E.FLANGE + 0.3
    inner_levels = []
    for z, d, slope in prof:
        if z < RING_H or z > CAP_H - BACK_T:
            continue
        din = d + CAP_WALL * math.sqrt(1 + slope * slope)
        din = max(din, lip_o + 0.5 - (z - RING_H))
        inner_levels.append((z, din))
    zt = CAP_H - BACK_T
    if inner_levels[-1][0] < zt:
        z, d, slope = [p for p in prof if p[0] >= zt][0]
        inner_levels.append((zt, d + CAP_WALL * math.sqrt(2)))
    cav = stack(inner_levels) | zspan(inset(lip_o + 0.5), -1, RING_H + 0.01)
    s = outer - cav
    # screw bosses: columns from the shell to the ring, counterbored from outside
    bosses = None
    for (x, y) in E.SCREWS:
        b = capped_cylinder((x, y, 0), (x, y, CAP_H), 5.5)
        bosses = b if bosses is None else bosses | b
    s |= bosses & outer
    for (x, y) in E.SCREWS:
        s -= capped_cylinder((x, y, -LIP_EXTRA), (x, y, CAP_H + 1), 1.7)
        s -= capped_cylinder((x, y, SEAT_Z), (x, y, CAP_H + 10), HEAD_D / 2)
    # locating lip into the housing
    lip = zspan(inset(lip_o) - inset(lip_o + 1.6), -E.LIP_H, 0.01) - screw_regions(E.BOSS_R + 0.6, -10, 1)
    s |= lip
    # pressure posts down onto the display PCBs
    tip = (E.FRONT_T + E.WINDOW_T + E.MODULE_T + E.FOAM) - HOUSING_DEPTH
    for (x, y) in E.POSTS:
        s |= capped_cylinder((x, y, tip), (x, y, zt + 0.5), E.POST_D / 2)
    # (no AMPS pattern here: a RAM base would cover the NMEA 2000 connectors. Mount through the
    #  M5 bracket pattern below; a RAM base can go on via an adapter plate.)
    # bracket mounting bosses (M5 inserts pressed in from outside; never break through)
    for (x, y) in mount_positions():
        s |= capped_cylinder((x, y, zt - 8), (x, y, zt + 0.5), MOUNT_BOSS_R)
        s -= capped_cylinder((x, y, CAP_H - MOUNT_INSERT_L), (x, y, CAP_H + 1), MOUNT_INSERT_D / 2)
    # add-on board bosses on the inside of the back face
    for (x, y) in aux_positions():
        s |= capped_cylinder((x, y, zt - AUX_H), (x, y, zt + 0.5), 3.5)
        s -= capped_cylinder((x, y, zt - AUX_H - 1), (x, y, zt - AUX_H + AUX_INSERT_L), AUX_INSERT_D / 2)
    if GLAND:
        gx, gy = GLAND
        s -= capped_cylinder((gx, gy, zt - 1), (gx, gy, CAP_H + 1), E.GLAND_D / 2)
    for (nx, ny) in N2K:                     # one NMEA 2000 panel connector per display
        s -= capped_cylinder((nx, ny, zt - 1), (nx, ny, CAP_H + 1), N2K_D / 2)
    for (ux, uy) in USB:
        s -= capped_cylinder((ux, uy, zt - 0.01), (ux, uy, zt + 1), E.USB_PILOT_D / 2) - \
             capped_cylinder((ux, uy, zt - 1), (ux, uy, zt + 2), E.USB_PILOT_D / 2 - 0.8)
        s -= capped_cylinder((ux, uy, zt - 1), (ux, uy, CAP_H + 1), 1.0)
    return s

LIP_EXTRA = 4.0

def front_cover():
    """Snap-on screen cover. z = 0 is its outside face (printed face down)."""
    o_in, o_out = -COVER_GAP, -(COVER_GAP + COVER_WALL)
    s = zspan(inset(o_out), 0, COVER_PLATE)
    s |= zspan(inset(o_out) - inset(o_in), COVER_PLATE - 0.01, COVER_PLATE + SKIRT)
    # snap rib on the inside of the skirt, 45-degree flanks
    rz = COVER_PLATE + SNAP_Z; r = 0.5
    core = extrude_to(inset(o_in), inset(o_in + r), r + 0.02).translate((0, 0, rz - r / 2)) | \
           extrude_to(inset(o_in + r), inset(o_in), r + 0.02).translate((0, 0, rz + r / 2))
    s |= zspan(inset(o_out), rz - r, rz + r) - core
    # shallow recess on the face for grip / a label
    s -= zspan(inset(o_out + 12), -1, 0.6)
    # If the cover wouldn't fit a 256 mm bed even diagonally, trim its end skirts flush with the
    # housing ends: it still snaps on along both long edges, and then fits the bed straight.
    W, Hh = E.OX + 2 * (COVER_GAP + COVER_WALL), E.OY + 2 * (COVER_GAP + COVER_WALL)
    if (W + Hh) / math.sqrt(2) > BED - 1:
        s &= zbox(-E.OX / 2, E.OX / 2, -BIG, BIG, -BIG, BIG)
    return s

def visor(print_orientation=True):
    """Sun hood: top + tapered sides, open at the bottom, held by two thumbscrews through the
    ends. Spacer pads on the inside bridge the gap that clears the front cover skirt."""
    o_in, o_out = -VISOR_GAP, -(VISOR_GAP + VISOR_WALL)
    OYv = E.OY + 2 * (VISOR_GAP + VISOR_WALL)
    s = zspan(inset(o_out) - inset(o_in), -HOOD - 1, HOUSING_DEPTH)
    k = HOOD / OYv
    s &= plane((0, k, 1), (0, -OYv / 2, 0))
    s &= zbox(-BIG, BIG, -E.OY / 2 + E.R_OUT, BIG, -BIG, BIG)     # open bottom
    for (x, y) in bump_positions():
        sx = 1 if x > 0 else -1
        s |= capped_cylinder((x + sx * 0.2, y, BUMP_Z), (x + sx * (VISOR_GAP + 0.5), y, BUMP_Z), BUMP_R)
        s -= capped_cylinder((x - sx * 5, y, BUMP_Z), (x + sx * 20, y, BUMP_Z), 1.7)
    if print_orientation:                       # lie it on its top face (fits a 256 bed diagonally)
        s = s.rotate(-math.pi / 2, X).translate((0, 0, OYv / 2))
    return s

def gasket():
    return E.gasket()

def configure(layout):
    global GLAND, USB, HOOD, N2K
    E.configure(layout)
    E.DEPTH = HOUSING_DEPTH
    # keep the gland / USB pilots on the flat part of the back face
    flat_y = E.OY / 2 - profile()[-1][1] - 9
    if layout == "side":
        dx = E.PX / 2 + E.GAP / 2
        # two NMEA 2000 connectors in the middle, behind the gap between the displays
        GLAND = None; N2K = [(0.0, 14.0), (0.0, -16.0)]
        USB = [(-dx - 32.0, -12.0), (dx + 32.0, -12.0)]
    elif layout == "single":
        # N2K connector low and USB-C pilot high on the centre line, clear of the bosses.
        # MEASURE: keep the connector body clear of the board's back terminal block.
        GLAND = None; N2K = [(0.0, -22.0)]; USB = [(0.0, 24.0)]
    else:
        dy = E.PY / 2 + E.GAP / 2
        GLAND = None; N2K = [(-32.0, dy + 15.0), (-32.0, -dy - 15.0)]
        USB = [(32.0, dy + 15.0), (32.0, -dy - 15.0)]
    HOOD = E.HOOD_D

PARTS = {"housing": housing, "back": back, "gasket": gasket, "front_cover": front_cover, "visor": visor}

def back_print():
    return back().rotate(math.pi, X).translate((0, 0, CAP_H))

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--layout", default="single", choices=["single", "side", "stacked"])
    ap.add_argument("--board", default="5B", choices=list(E.BOARDS))
    ap.add_argument("--step", type=float, default=0.3)
    ap.add_argument("parts", nargs="*", default=list(PARTS))
    a = ap.parse_args()
    E.set_board(a.board)
    configure(a.layout)
    prefix = {"single": "pod_single_", "side": "pod_dual_", "stacked": "pod_stacked_"}[a.layout]
    prefix += {"4.3": "", "4.3B": "43b_", "5B": "5b_"}[a.board]
    for w in a.parts:
        f = back_print() if w == "back" else PARTS[w]()
        step = a.step / 2 if w == "gasket" else a.step
        f.save(f"{prefix}{w}.stl", step=step, verbose=False)
        print(f"wrote {prefix}{w}.stl")
