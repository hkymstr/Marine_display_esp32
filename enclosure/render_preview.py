#!/usr/bin/env python3
"""Ray-march the enclosure SDFs into shaded preview images (no mesh needed)."""
import sys, numpy as np
sys.path.insert(0, ".")
import build_enclosure as E
from PIL import Image, ImageDraw, ImageFont

def look_at(eye, target, up=(0, 0, 1)):
    f = np.array(target, float) - eye; f /= np.linalg.norm(f)
    r = np.cross(f, up); r /= np.linalg.norm(r)
    u = np.cross(r, f)
    return f, r, u

def render(f, eye, target, W=900, H=650, fov=32, bg=(245, 246, 248), color=(70, 80, 92), colorf=None, upv=(0, 0, 1)):
    eye = np.array(eye, float)
    fw, rt, up = look_at(eye, target, upv)
    t = np.tan(np.radians(fov) / 2)
    xs = (np.arange(W) - W / 2 + 0.5) / (H / 2) * t
    ys = -(np.arange(H) - H / 2 + 0.5) / (H / 2) * t
    X, Y = np.meshgrid(xs, ys)
    d = fw[None, None] + X[..., None] * rt + Y[..., None] * up
    d = (d / np.linalg.norm(d, axis=-1, keepdims=True)).reshape(-1, 3)
    n = d.shape[0]
    dist = np.zeros(n); alive = np.ones(n, bool); hit = np.zeros(n, bool)
    for _ in range(1200):
        idx = np.nonzero(alive)[0]
        if not len(idx): break
        p = eye + d[idx] * dist[idx, None]
        s = f(p).reshape(-1)
        dist[idx] += np.maximum(s * 0.8, 0.15)
        h = s < 0.003
        hit[idx[h]] = True; alive[idx[h]] = False
        alive[idx[dist[idx] > 3000]] = False
    img = np.tile(np.array(bg, float), (n, 1))
    idx = np.nonzero(hit)[0]
    p = eye + d[idx] * dist[idx, None]
    e = 0.05
    nrm = np.stack([f(p + [e, 0, 0]).reshape(-1) - f(p - [e, 0, 0]).reshape(-1),
                    f(p + [0, e, 0]).reshape(-1) - f(p - [0, e, 0]).reshape(-1),
                    f(p + [0, 0, e]).reshape(-1) - f(p - [0, 0, e]).reshape(-1)], 1)
    nrm /= np.linalg.norm(nrm, axis=1, keepdims=True) + 1e-9
    L1 = np.array([-0.4, -0.6, 0.7]); L1 /= np.linalg.norm(L1)
    L2 = np.array([0.6, 0.3, 0.4]); L2 /= np.linalg.norm(L2)
    diff = 0.25 + 0.6 * np.clip(nrm @ L1, 0, 1) + 0.25 * np.clip(nrm @ L2, 0, 1)
    rim = np.clip(1 + (nrm * d[idx]).sum(1), 0, 1) ** 3 * 0.25
    base = colorf(p) if colorf else np.array(color, float)[None]
    c = base * diff[:, None] + 255 * rim[:, None]
    img[idx] = np.clip(c, 0, 255)
    return Image.fromarray(img.reshape(H, W, 3).astype(np.uint8))

def assembly(explode=1.0):
    H, C, G = E.housing(), E.cover(), E.gasket()
    gz = E.DEPTH + 14 * explode          # gasket bottom
    cz = E.DEPTH + 30 * explode          # cover inner face
    dz = -0.0 - 0 * explode
    def disp(p):                          # stand-in display module: window + glass/PCB block
        q = np.abs(p - [0, 0, 0]) ; x = np.abs(p[:, 0]); y = np.abs(p[:, 1]); z = p[:, 2]
        z0 = E.FRONT_T - 26 * explode; z1 = z0 + E.WINDOW_T + E.MODULE_T
        dx = x - E.GLASS[0] / 2; dy = y - E.GLASS[1] / 2; dzz = np.maximum(z0 - z, z - z1)
        o = np.stack([dx, dy, dzz], 1)
        return np.linalg.norm(np.maximum(o, 0), axis=1) + np.minimum(o.max(1), 0)
    def parts(p):
        h = H(p).reshape(-1)
        g = G(p - [0, 0, gz]).reshape(-1)
        cp = p.copy(); cp[:, 2] = cz + E.COVER_T - p[:, 2]; cp[:, 1] = -p[:, 1] * 0 + p[:, 1]
        c = C(cp).reshape(-1)
        d = disp(p - [0, 0, 0])
        return np.stack([h, g, c, d], 1)
    f = lambda p: parts(p).min(1)
    cols = np.array([(150, 156, 165), (40, 40, 40), (150, 156, 165), (25, 60, 110)], float)
    colorf = lambda p: cols[parts(p).argmin(1)]
    return f, colorf

if __name__ == "__main__":
    H, C, G = E.housing(), E.cover(), E.gasket()
    LG = (150, 156, 165)
    views = [
        ("housing_front", H, (-150, -220, -170), (0, 0, 15), LG, None),
        ("housing_inside", H, (120, -170, 230), (0, 0, 10), LG, None),
        ("cover_inside", C, (110, -160, 170), (0, 0, 5), LG, None),
    ]
    af, ac = assembly()
    views.append(("exploded", af, (230, -330, 200), (0, 0, 20), LG, ac))
    out = []
    for name, f, eye, tgt, col, cf in views:
        im = render(f, eye, tgt, color=col, colorf=cf)
        im.save(f"{name}.png"); out.append((name, im)); print(name)
    W, Hh = out[0][1].size
    sheet = Image.new("RGB", (W * 2, Hh * 2), "white")
    dr = ImageDraw.Draw(sheet)
    try: font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 26)
    except Exception: font = None
    labels = ["Housing - front (window side)", "Housing - inside", "Back cover - inside",
              "Exploded: display + window, housing, gasket, cover"]
    for i, (name, im) in enumerate(out):
        x, y = (i % 2) * W, (i // 2) * Hh
        sheet.paste(im, (x, y)); dr.text((x + 20, y + 16), labels[i], fill=(30, 30, 30), font=font)
    sheet.save("enclosure_preview.png")
