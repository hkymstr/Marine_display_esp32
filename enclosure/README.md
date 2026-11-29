# Single-display pod: Waveshare ESP32-S3-Touch-LCD-5B (current build)

One 5" 1024 × 600 display, with 7–36 V and CAN on its terminals. It's the same NavPod-style design as the dual pod below: contoured back shell, snap-on front cover, visor, a gasketed seal, and one NMEA 2000 panel connector.

![5B section](pod_5b_section.png)

![5B back face](pod_5b_back_face.png)

**Size:** 142.6 × 114.2 × 40 mm. The window is 110 × 67 mm. All parts print easily on a 256 mm bed.

**Files:**
- STLs: `pod_single_5b_stl.zip` (housing, back, gasket, front cover, visor)
- Parts list: `BOM_single_5b.csv`
- Build: `python3 pod_enclosure.py` (5B single is now the default), or `--board 5B --layout single`

**Back face:**
- One NMEA 2000 connector, low on the centre line (`N2K` in `pod_enclosure.py`).
- An optional USB-C bulkhead pilot, high on the centre line.
- Four M5 bracket inserts on a 100 × 50 mm pattern.
- Four spare M2.5 bosses inside.
- Six M3 screws hold the back on.

**Wiring:** connector pins 2 and 3 go to the 5B's 7–36 V input, and pins 4 and 5 go to CAN H/L, with ferrules on the wire ends. No buck converter is needed.

**Measure your 5B before printing.** Waveshare publishes only the 127.7 × 87.45 mm outline. Check these in `build_enclosure.py` (`BOARDS["5B"]`):
- **`module_t`** (default 9 mm): front of the glass to the back of the PCB at its corners. This sets the post length.
- **`aa`** (default 108.0 × 64.8 mm) and **`AP_OFFSET`:** the visible screen size, and whether it's centred on the outline.
- **Connector position:** the NMEA 2000 connector body reaches about 17 mm into the case at the lower centre. Make sure it clears the board's back terminal block, or move `N2K`.
- **Posts:** they press about 6 mm in from the PCB corners. Make sure no parts sit there.

---

# NavPod-style dual enclosure (two displays side by side)

**Built for the Waveshare ESP32-S3-Touch-LCD-4.3B.** It's 550 nits, about twice as bright as the plain 4.3, and takes 12 V and CAN on its back terminal block. The original 4.3 version is still available with `--board 4.3`.

![Dual pod preview](pod_dual_preview.png)

![Side section](pod_section.png)

![Back face](pod_back_face.png)

Parts list: `BOM_dual_pod.csv`. STLs: `pod_dual_43b_stl.zip` (housing, back, gasket, front cover, visor; meshed at 0.3 mm).

**Size (4.3B):** 254.2 × 101.8 × 40 mm. The 4.3 version is 253.4 × 94.5 × 40 mm.

**Measure your 4.3B before printing.** I designed this from Waveshare's 112.4 × 75.1 mm outline without their drawing. Check these and change them in `build_enclosure.py`:
- **`module_t` in `BOARDS["4.3B"]`** (default 9 mm): front of the glass to the back of the PCB at its corners. This sets the post length.
- **`AP_OFFSET`:** if the visible screen isn't centred on the 112.4 × 75.1 outline, shift the window.
- **Pressure posts:** they press about 6 mm in from each corner of the PCB back. Make sure the back terminal block isn't there.

| Part | File | Print | Material |
|---|---|---|---|
| Front housing | `pod_dual_43b_housing.stl` | front face down | ASA / PETG |
| Contoured back shell | `pod_dual_43b_back.stl` | back face down, no supports (the curve rolls into a 45° slope) | ASA / PETG |
| Gasket | `pod_dual_43b_gasket.stl` | flat | TPU 95A (or 2.0 mm silicone O-ring cord) |
| Front cover | `pod_dual_43b_front_cover.stl` | face down | ASA / PETG |
| Sun visor | `pod_dual_43b_visor.stl` | lying on its top face (as exported) | ASA / PETG |

**Print bed:** every part fits a 256 × 256 mm bed (Bambu X1/P1/A1 and similar). The housing, back and front cover (254.2 mm) fit straight; the visor (265 × 58 mm, lying on its top) fits diagonally. On the 4.3B the front cover's end skirts are trimmed flush with the housing so it fits. It snaps on along both long edges.

## How it goes together

- **Housing:** two window pockets with corner locators, a gasket groove in the rear rim, and 8 × M3 heat-set inserts (4 corners plus 2 along each long edge).
- **Back shell:**
  - The 8 screws go in from the back, through counterbores sunk into the curved surface (like the NavPod).
  - Use **M3 × 12** socket heads.
  - Eight pressure posts, two per display corner pair, hold the displays against the windows. Put 3 mm foam on their ends.
- **Back face, flat area 226 × 67 mm** (see `pod_back_face.png`):
  - **Two NMEA 2000 panel connectors**, one per display, in the centre behind the gap between the screens. That's the only spot with full depth behind it.
    - Use M12 A-coded 5-pin **male** panel receptacles, IP67/68, with a front nut, e.g. Amphenol HMC-05PMMS-SF8001 or Actisense A2K-PMW-M.
    - The hole is 15.5 mm for a PG9 thread (`N2K_D`). Step-drill it to 16.2 mm if your connector is M16 × 1.5. Check its datasheet.
  - **Four M5 bracket-mount inserts** on a 140 × 40 mm pattern. Use M5 × 10 heat-set inserts pressed in from outside; they're blind, so the back stays sealed. They take a rail clamp, a flat bracket or a swing arm. A RAM ball base goes on via an adapter plate. There's no direct AMPS pattern, because a RAM base would cover the connectors.
  - A USB-C bulkhead pilot behind each display. Drill only if you want to program without opening the case.
- **Inside the back: add-on board bosses**, four per display on a 40 × 25 mm pattern, 6 mm tall, for M2.5 heat-set inserts. They take a board up to about 48 × 33 mm. They're spare on the 4.3B; use them for an ISO1042 isolator later, or the buck converter on the 4.3. There's about 23 mm from the inside of the back to the display PCBs.
- **Front cover:** snaps over the front of the housing. A 0.5 mm rib inside the 7 mm skirt clicks into a V-groove around the housing.
- **Visor:**
  - Top hood plus tapered sides; open at the bottom.
  - Slides on from the front.
  - Fixed with two **M3 thumbscrews** through its ends into blind M3 × 3 heat-set inserts. The inserts sit in internal pads behind the housing's end walls, so the wall is never pierced and the outside stays flush.
  - Spacer pads inside the visor bridge the gap that clears the front cover, so the cover goes on and off with the visor in place.

## Wiring each NMEA 2000 connector

Each display gets its own drop cable from a T on the backbone.

**Connector pins (NMEA 2000 standard):**

| Pin | Signal | Wire colour |
|---|---|---|
| 1 | Shield | bare |
| 2 | NET-S, +12 V | red |
| 3 | NET-C, 0 V | black |
| 4 | CAN-H | white |
| 5 | CAN-L | blue |

**Inside the case (4.3B):** wire straight to the board's back terminal block, with ferrules on the wire ends.
- Pins 2 and 3 go to the 7–36 V power input.
- Pins 4 and 5 go to CAN H/L.
- No buck converter is needed. The 4.3 version needs a 12 → 5 V buck converter on the add-on bosses instead.
- Don't terminate inside the display. The backbone has its own terminators.

## Building other layouts

`pod_enclosure.py` takes `--layout single|side|stacked`. Parameters (housing depth, back-shell height and curve radius, visor hood depth, snap fit) are at the top of the file. `build_enclosure.py` holds the shared display parameters, including `MODULE_T` and `WINDOW_T`.

```
git clone https://github.com/fogleman/sdf sdflib
python3 pod_enclosure.py                          # 4.3B, side by side, all parts
python3 pod_enclosure.py --board 4.3              # original 4.3 version
python3 pod_enclosure.py visor                    # one part
```

---

# Original single-display enclosure (flat back)

A 3D-printable, gasketed housing for the marine display, with a protective front window.

![Enclosure preview](enclosure_preview.png)

**Overall size:** 138.4 × 94.4 × 38 mm (housing 33 mm plus a 5 mm cover).

## Files

| File | What |
|---|---|
| `enclosure.scad` | Parametric OpenSCAD source. Edit the parameters at the top, then render and export. |
| `enclosure_stl.zip` | Ready-to-print `housing.stl`, `cover.stl`, `gasket.stl` (plus the .scad) |
| `build_enclosure.py` | Builds the same STLs without OpenSCAD (Python SDF and marching cubes) |
| `render_preview.py` | Makes `enclosure_preview.png` |

The zipped STLs are meshed at 0.3 mm. For smaller, crisper files, open `enclosure.scad` in [OpenSCAD](https://openscad.org), set `PART`, then press F6 and export.

## Measure before printing

Waveshare publishes only the outline (106.1 × 67.8 mm). Check these against your board and adjust `enclosure.scad`:

- **`MODULE_T`** (default 9 mm): front of the touch glass to the back of the PCB, where the four posts press. This sets the post length.
- **`AP_OFFSET`**: if the active screen area isn't centred on the glass, shift the aperture.
- **USB-C ports.** The box has about 12 mm of room at each end for **right-angle** USB-C plugs. A straight plug won't fit.

## Design

**Front:**
- Chamfered viewing aperture.
- The window and the display's touch glass stack in one pocket. The window's front face sits on a 4.5–6 mm lip around the aperture; that lip is the front seal.
- L-shaped corner locators centre the display. They're corner-only, to stay clear of the panel's flex cable.

**Rim seal:**
- A 45° inward flange gives a land for a 2.6 × 1.5 mm groove.
- Use 2.0 mm silicone O-ring cord, or print `gasket.stl` in TPU 95A.

**Screws:**
- 6 × M3 heat-set inserts: four corners plus the middle of each long side, so the long sides don't bow.
- The cover takes M3 × 10 socket-head screws in counterbores.

**Cover:**
- A locating lip.
- Four pressure posts that hold the display against the window. Put 3 mm closed-cell foam pads on their ends.
- **PG7 cable gland** (12.7 mm hole) for the 12 V and NMEA 2000 drop cable.
- **USB-C bulkhead pilot:** a 16 mm ring and a centre mark only. Drill it to the size of your waterproof USB-C panel connector, so programming doesn't mean opening the case. Leave it undrilled if you'll open the cover to program.
- **RAM/AMPS mount pattern** (38.1 × 30.2 mm): M4 heat-set inserts pressed in from the outside. It takes a RAM ball base.

## Front window: keeping touch working

Capacitive touch works through a cover as long as there's **no air gap**. An air gap of even a fraction of a millimetre makes touch erratic or dead. Choose one:

1. **Easiest: tempered-glass screen protector for a 4.3" GPS** (about 96.5 × 55.3 mm, 0.3–0.4 mm thick). It has its own silicone adhesive layer and works like a phone protector. Anti-glare (matte) versions are better in sun. Set `WINDOW_T = 0.4`, or `0` if it fits inside the aperture.
2. **Full-size window bonded with OCA:** 1 mm polycarbonate or glass cut to 106.0 × 67.7 mm and bonded to the touch glass with optically clear adhesive. Use OCA film, or UV-cure LOCA from a phone-repair kit. Industry cover lenses run 0.3–3 mm, so 1 mm is easy for the GT911. Set `WINDOW_T` to the window plus the adhesive, about 1.2 mm.
3. **Loose 1 mm window, unbonded:** it may work if it's pressed flat, but expect dead spots. Test before sealing.

**Whatever you choose:**
- **Seal the window's front edge to the lip** with a ring of clear marine silicone or 3M VHB.
- **Expect false touches from water on the screen.** This happens on every capacitive display, including the commercial ones. The software can add a touch lock later if it's a problem.

## Printing

- **Material:** ASA (UV-stable, best outdoors) or PETG. A light colour runs much cooler in the sun. TPU 95A for the gasket.
- **Housing:** front face down, no supports needed (the flange is a 45° chamfer). **Cover:** outside face down.
- **For a watertight print:** 4+ perimeters, 5+ top/bottom layers, and slightly higher flow or temperature for good layer bonding. FDM walls can weep at layer lines, so for real immersion resistance brush the inside with thin epoxy or use vapour-smoothed ASA.
- **Inserts:** set M3 × 5.7 heat-set inserts in the housing and M4 inserts in the cover's AMPS bosses.

## Assembly

1. Bond or apply the window to the display (see above). Run a silicone or VHB ring on the housing's front lip, then drop the display in face down.
2. Fit the cable gland and, if used, the USB-C bulkhead. Cable to the board with a right-angle USB-C lead or the 5 V pins.
3. Stick foam pads on the posts. Lay the O-ring cord or TPU gasket in the groove.
4. Screw on the cover evenly, in a cross pattern.

**Heat:** the board draws about 2–2.5 W with the backlight at full. A sealed box in direct sun can get hot, so mount it shaded if you can, and use a light colour. For condensation, a vented M12 Gore-type membrane plug can go in place of the USB pilot.
