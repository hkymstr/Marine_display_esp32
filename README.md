# Marine Display ESP32

A touch-screen boat instrument display for the **Waveshare ESP32-S3-Touch-LCD-4.3** and **4.3B** (800×480). It gets its data either from a **Signal K** server over WiFi, or straight off the **NMEA 2000** backbone over CAN. You choose the source on the display's Setup screen.

> **Status:**
> - **4.3 with WiFi / Signal K:** tested on hardware (the same code path as the [`waveshare-4.3-signalk`](https://github.com/hkymstr/Marine_display_esp32/tree/waveshare-4.3-signalk) branch).
> - **NMEA 2000 / CAN source, and the 4.3B:** compile-checked only, not yet run on a board.
> - **Swipe pages and heading-up compass:** new in this build.

📘 **How to program it:** [docs/PROGRAMMING.md](docs/PROGRAMMING.md)
🧰 **What we learned bringing it up:** [docs/LESSONS_LEARNED.md](docs/LESSONS_LEARNED.md)

---

## Features

- **Two data sources**, selected in Setup and saved to flash:
  - **WiFi / Signal K:**
    - WebSocket subscription at 1–10 Hz
    - **Find** button that discovers the server automatically over mDNS
    - WiFi network scan
  - **NMEA 2000 / CAN:**
    - reads the backbone directly in listen-only mode (never transmits, never claims an address)
    - built-in TWAI driver for the S3
- **Full-screen pages** with **wrap-around swipe**: Boat → Electrical → Engine → Temperature → Boat.
- **Slim bottom bar:**
  - page name and page dots
  - a **gear** button that opens Setup, which isn't part of the swipe loop
- **Boat page:** heading-up steer display in the style of a B&G Triton:
  - the rose rotates so the heading is always at the top, with a heading box under the lubber mark
  - red and green close-hauled sectors
  - a blue **T** true-wind marker with a wind line, and an amber COG marker
  - a boat silhouette in the centre, with see-through red/green cones (20–60° off the bow)
  - a large **TWD** (true wind direction) box inside the rose
  - corners: **BSPD**, **TWA** (red for port, green for starboard), **DEPTH**, **TWS**
- **Electrical:** volts and amps for three battery channels (House / Solar / Pi by default).
- **Engine:** RPM, coolant temperature, oil pressure, hours.
- **Temperature:** air temperature, humidity, barometric pressure (inHg, 2 decimals), water temperature.
- **Big numbers:** built-in Montserrat SemiBold digit fonts at 150/120/96/75/60 px.
  - Boat, Engine and Temperature values start at 150 px; Electrical values are fixed at 75 px max.
  - Any value of 100 or more drops its decimals (depth 143, air 104°, current -113).
  - If a value still doesn't fit its tile, it steps down to the next font size automatically.
- **Automatic day/night theme** from the sun's elevation, using GPS position and time from either source. Tap the compass to cycle Auto / Day / Night.
- **Derived values when sensors don't provide them:**
  - true wind from apparent wind plus boat speed
  - true heading from magnetic heading plus variation
  - COG for the compass when there's no heading sensor
- **Stale data** shows `--` after 5 s.
- **Link status icon** in the bottom bar, left of the gear:
  - green: data is flowing
  - amber: connected but no data
  - red: no connection
  The WiFi build shows a WiFi symbol with "SK"; the CAN build shows a bus icon (backbone with drops) with "N2K".
- **Auto-reconnect to Signal K.** The WebSocket runs on its own task with a 5 s ping heartbeat and a 15 s no-data watchdog. Restarting or power-cycling the Signal K server recovers by itself (about 10–20 s), and the touch screen stays responsive while it retries.
- **Self-contained drivers** for the RGB panel (esp_lcd), the GT911 touch controller, and the CH422G expander. No Waveshare demo code is needed.

## Screens

Rendered from the actual firmware drawing code (LVGL on a host PC):

![Pages](docs/screens/pages.png)

![Light theme and Setup](docs/screens/light_and_setup.png)

## Enclosure

A 3D-printable waterproof housing with a front window, gasketed back cover, cable gland and RAM/AMPS mount: see [enclosure/README.md](enclosure/README.md).

## Repository layout

```
marine_display/
  marine_display.ino   Main sketch (both boards, both data sources)
  lv_conf.h            LVGL 8.4 config: copy to <sketchbook>\libraries\
  font_d150.c ... font_d60.c   Built-in big digit fonts (compiled automatically)
docs/
  PROGRAMMING.md       Step-by-step programming guide
  LESSONS_LEARNED.md   Bring-up notes, pitfalls, verified pin map
tools/
  make_digit_fonts.py  Regenerates font_dNNN.c (Python + Pillow + Montserrat TTF)
  make_fonts.sh        Older lv_font_conv script (no longer needed)
enclosure/             3D-printable waterproof housing (OpenSCAD + STLs)
extras/legacy/         Earlier single-source sketches, kept for reference
```

## Quick start

1. Install Arduino IDE 2.x with **esp32 by Espressif 3.0.x/3.1.x**, plus these libraries:
   - **lvgl 8.4.0**
   - **ArduinoJson 7**
   - **WebSockets** (Markus Sattler)
   - **NMEA2000** (Timo Lappalainen)
2. Copy `marine_display/lv_conf.h` to `<sketchbook>\libraries\lv_conf.h`.
3. In `marine_display.ino`, set `BOARD_43B` to `0` for the 4.3 or `1` for the 4.3B.
4. Set the Tools menu:

   | Setting | Value |
   |---|---|
   | Board | ESP32S3 Dev Module |
   | Port | the **UART** USB-C socket |
   | USB CDC On Boot | **Disabled** |
   | PSRAM | **OPI PSRAM** |
   | Flash / Partition | 8MB + *8M with spiffs* (4.3), or 16MB + *16M Flash (3MB APP)* (4.3B) |

5. Upload, then press RESET. Tap the **gear** to choose the source and enter your WiFi details.

Full details and troubleshooting: [docs/PROGRAMMING.md](docs/PROGRAMMING.md).

## Hardware

| | 4.3 | 4.3B |
|---|---|---|
| Display / touch pins | same | same |
| CAN TX / RX | GPIO 20 / 19, shared with native USB via CH422G EXIO5 | GPIO 15 / 16 |
| Flash / PSRAM | 8 MB / 8 MB octal | 16 MB / 8 MB octal |
| Power | 5 V via USB-C | 5 V via USB-C, or 7–36 V terminal block |

### NMEA 2000 wiring (CAN source)

| NMEA 2000 (Micro-C) | Pin | Board |
|---|---|---|
| NET-H (CAN-H) | 4 (white) | CAN H |
| NET-L (CAN-L) | 5 (blue) | CAN L |
| NET-C (GND) | 3 (black) | GND |
| NET-S (+12 V) | 2 (red) | 7–36 V input (4.3B), or through a 5 V converter (4.3) |

- Don't terminate a drop cable. The backbone already has 120 Ω at each end.
- The onboard transceiver isn't isolated. For a permanent install, consider an isolated transceiver.

## Data mapping

| Value | Signal K path | NMEA 2000 PGN |
|---|---|---|
| Heading (true or magnetic), variation | `navigation.headingTrue`, `headingMagnetic`, `magneticVariation` | 127250, 127258 |
| Boat speed / SOG / COG | `navigation.speedThroughWater`, `speedOverGround`, `courseOverGroundTrue` | 128259, 129026 |
| Apparent / true wind | `environment.wind.speedApparent`, `angleApparent`, `speedTrue`, `angleTrueWater` | 130306 |
| Depth | `environment.depth.belowTransducer` | 128267 |
| Batteries (3 channels) | `electrical.batteries.<id>.voltage/current` | 127508 (instances 0/1/2) |
| Engine | `propulsion.port.revolutions/temperature/oilPressure/runTime` | 127488, 127489 |
| Air / water temperature | `environment.outside.temperature`, `environment.water.temperature` | 130310, 130312, 130316 |
| Humidity / pressure | `environment.inside.relativeHumidity`, `environment.outside.pressure` | 130313, 130314, 130310 |
| Position / time (for day/night) | `navigation.position`, `navigation.datetime` | 129025, 126992 |

Battery names, Signal K paths, and NMEA 2000 instances are set at the top of the sketch.

## Branches

- **`main`:** this unified build.
- **`waveshare-4.3-signalk`:** the first tested build (4.3, WiFi only, tab layout), kept as a known-good reference.
