#!/usr/bin/env python3
import sys, numpy as np
sys.path.insert(0, ".")
import pod_enclosure as P, build_enclosure as E
from render_preview import render
from PIL import Image, ImageDraw, ImageFont

P.configure(sys.argv[1] if len(sys.argv) > 1 else "side")
H, B, FC, V = P.housing(), P.back(), P.front_cover(), P.visor(print_orientation=False)
D = P.HOUSING_DEPTH

def screens(p):
    d = np.full(len(p), 1e9)
    for cx, cy in E.CENTERS:
        o = np.stack([np.abs(p[:, 0] - cx) - E.AX / 2 - 1, np.abs(p[:, 1] - cy) - E.AY / 2 - 1,
                      np.maximum(E.FRONT_T + 0.3 - p[:, 2], p[:, 2] - E.FRONT_T - 3)], 1)
        d = np.minimum(d, np.linalg.norm(np.maximum(o, 0), axis=1) + np.minimum(o.max(1), 0))
    return d

def scene(cover_on, visor_on, explode=0.0):
    def parts(p):
        n = len(p); inf = np.full(n, 1e9)
        bp = p - [0, 0, D + 40 * explode]
        cp = p + [0, 0, P.COVER_PLATE + 50 * explode]
        vp = p + [0, 0, 90 * explode]
        return np.stack([H(p).reshape(-1), B(bp).reshape(-1), screens(p),
                         FC(cp).reshape(-1) if cover_on else inf,
                         V(vp).reshape(-1) if visor_on else inf], 1)
    pal = np.array([(226, 228, 231), (226, 228, 231), (20, 28, 40), (205, 210, 216), (240, 241, 243)], float)
    return (lambda p: parts(p).min(1)), (lambda p: pal[parts(p).argmin(1)])

shots = [
    ("Front, visor on", scene(False, True), (-260, 170, -470), (0, 0, 15)),
    ("Back: contoured shell", scene(False, False), (300, 150, 430), (0, 0, 20)),
    ("Front cover on (visor on)", scene(True, True), (-260, 170, -470), (0, 0, 15)),
    ("Exploded", scene(True, True, 1.0), (-520, 260, -380), (0, 0, 10)),
]
ims = []
for t, (f, cf), eye, tgt in shots:
    ims.append((render(f, eye, tgt, W=900, H=600, colorf=cf, upv=(0, 1, 0), color=(200, 200, 200)), t)); print(t)
W, Hh = ims[0][0].size
sheet = Image.new("RGB", (W * 2, Hh * 2), "white"); dr = ImageDraw.Draw(sheet)
try: font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 26)
except Exception: font = None
for i, (im, t) in enumerate(ims):
    x, y = (i % 2) * W, (i // 2) * Hh
    sheet.paste(im, (x, y)); dr.text((x + 20, y + 16), t, fill=(30, 30, 30), font=font)
sheet.save("pod_dual_preview.png")
