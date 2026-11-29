# Waterproof enclosure: Waveshare ESP32-S3-Touch-LCD-4.3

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
