# N2K Compass Display

A standalone NMEA 2000 instrument display built on the **Waveshare ESP32-S3-Touch-LCD-4.3B** (800×480 touch screen). It reads data straight off the NMEA 2000 backbone through the board's CAN port. It needs no WiFi, Signal K server, or Raspberry Pi.

> **Status:** first draft, not yet compiled or tested on hardware. Check the CAN pins (see [Configuration](#configuration)) before you connect it to a live backbone.

---

## Features

- **Boat page:** north-up compass in the centre with a red heading arrow, a green true-wind-direction marker, and an amber COG marker. Large corner readouts show boat speed, true wind speed, true wind angle (red for port, green for starboard), and depth.
- **Electrical, Engine, and Temperature pages:** 2×2 grids of 110 pt numbers.
- **Settings page:**
  - Screen update rate: 1, 2, 4, or 10 Hz
  - Display mode: Auto, Day, or Night
  - Live bus status (messages per second)
  - Settings are saved to flash.
- **Automatic day/night theme:** computes the sun's elevation from GPS position and time taken off the bus. There's no time zone or daylight-saving setting.
- **True wind:** uses true wind from the instrument if it sends it, and otherwise calculates it from apparent wind and boat speed.
- **True heading:** applies the magnetic variation from the bus when the compass only reports magnetic heading.
- **Listen-only:** the display never transmits and never claims a bus address.
- **Stale data:** a value that hasn't updated for 5 seconds shows `--` instead of a frozen number.

## Screens

| Tab | Contents |
|---|---|
| **Boat** | Boat speed (STW, or SOG if there's no log) · TWS · TWA · Depth · compass with HDG, TWD, and COG |
| **Electrical** | House V · House A · House SOC · Start V |
| **Engine** | RPM · Coolant °F · Oil pressure psi · Hours |
| **Temperature** | Water · Air · Engine room · Fridge (°F) |
| **Settings** | Update rate · Display mode · Bus status |

Tap the compass to cycle the display mode (Auto → Day → Night).

---

## Hardware

| Item | Notes |
|---|---|
| Waveshare ESP32-S3-Touch-LCD-4.3B | ESP32-S3 N16R8, 4.3" 800×480 IPS, capacitive touch, onboard CAN transceiver, 7–36 V terminal-block input |
| NMEA 2000 drop cable + Micro-C T | Connects to the backbone |
| (Optional) enclosure | The board isn't waterproof. For a cockpit mount, use a gasketed box with a clear window. |

### Wiring

| NMEA 2000 (Micro-C) | Pin | 4.3B terminal block |
|---|---|---|
| NET-S (+12 V) | 2 (red) | DC IN + (7–36 V) |
| NET-C (GND) | 3 (black) | GND |
| NET-H (CAN-H) | 4 (white) | CAN H |
| NET-L (CAN-L) | 5 (blue) | CAN L |
| Shield | 1 | leave unconnected at the device end |

- **Don't terminate the drop.** The backbone already has a 120 Ω terminator at each end. If the board has a termination resistor or jumper, disable it.
- **Isolation:** the onboard CAN transceiver isn't isolated. That's fine for development, but a permanent install is better practice with an isolated transceiver.
- **Load:** the 4.3B draws roughly 2–3 LEN at 12 V. Confirm it with a meter if your backbone is near its power budget.

---

## Software setup

### 1. Toolchain

- Arduino IDE 2.x
- **ESP32 by Espressif Systems** board package: use the version Waveshare's 4.3B examples specify (3.0.7 at the time of writing).
- Board settings (Tools menu):

  | Setting | Value |
  |---|---|
  | Board | ESP32S3 Dev Module |
  | Port | COM port of the USB-C socket labeled **UART** |
  | USB CDC On Boot | **Disabled** (Serial output goes to the UART socket) |
  | Flash Size | 16MB on the 4.3B (8MB on the original 4.3) |
  | Partition Scheme | any with a **3MB APP**, e.g. *16M Flash (3MB APP/9.9MB FATFS)* or *8M with spiffs* |
  | PSRAM | **OPI PSRAM**. QSPI or Disabled gives a black screen. |

- Full step-by-step programming instructions, with troubleshooting: [docs/LESSONS_LEARNED.md](docs/LESSONS_LEARNED.md).

### 2. Libraries

| Library | Source |
|---|---|
| NMEA2000 | <https://github.com/ttlappalainen/NMEA2000> (use a recent version: `ParseN2kDCStatus` with the capacity field is needed) |
| LVGL 8.3/8.4 | Use the copy in Waveshare's 4.3B Arduino package |
| ESP32_Display_Panel, ESP32_IO_Expander | From Waveshare's 4.3B Arduino package |
| Preferences | Built into the ESP32 core |

> **NMEA2000_esp32 is not used.** It drives the original ESP32's CAN registers directly and doesn't support the S3. The sketch includes its own small TWAI driver class (`tNMEA2000_twai`).

### 3. LVGL configuration (`lv_conf.h`)

```c
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_22 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_SPRINTF_CUSTOM     1   // lets lv_label_set_text_fmt print floats
```

### 4. Large digit fonts

The built-in fonts stop at 48 pt, so two digits-only fonts are generated (72 pt and 110 pt). Including only digits and a few symbols keeps them small in flash.

```bash
npm i -g lv_font_conv
# download Montserrat from Google Fonts, then:
tools/make_fonts.sh /path/to/Montserrat-SemiBold.ttf
```

This writes `font_big_72.c` and `font_huge_110.c` into `n2k_compass_display/`, where Arduino compiles them automatically.

To build before generating them, set `#define USE_CUSTOM_FONTS 0` to fall back to Montserrat 48.

### 5. Display initialisation

The sketch leaves display, touch, and LVGL setup to Waveshare's own code, because the 4.3B uses a CH422G IO expander for reset and backlight. Copy the init code from Waveshare's 4.3B LVGL Arduino demo into `setup()` where marked:

```cpp
// >>> Waveshare 4.3B display + touch + LVGL init goes here (from their demo) <<<
```

- If Waveshare's port runs LVGL in its own task, wrap `buildUi()` and `applyTheme()` in its LVGL lock. The refresh runs as an `lv_timer`, so it's already in the right context.
- If LVGL is **not** in its own task, uncomment `lv_timer_handler()` in `loop()`.
- **Set the RGB panel's `bounce_buffer_size_px` to 0.** This sketch saves settings to flash. With a bounce buffer, any flash write (Preferences, WiFi config) crashes the chip with *"Cache disabled but cached memory region accessed"*. Without it, expect occasional minor glitches; lowering the pixel clock (e.g. 14 MHz) reduces them.
- PSRAM must be **OPI**. The RGB frame buffer lives there.

---

## Uploading (summary)

1. Plug into the **UART** USB-C socket, select its COM port, and set **USB CDC On Boot: Disabled**.
2. Click **Upload**. If it stops at `Connecting...`, unplug the board, **hold BOOT**, plug it back in, release BOOT, and upload again.
3. Press **RESET** after "Hard resetting", then open the Serial Monitor at **115200**.
4. Only one program can use a COM port at a time. Close other Arduino windows or terminals that have it open.

Details and fixes for every issue found during bring-up: [docs/LESSONS_LEARNED.md](docs/LESSONS_LEARNED.md).

---

## Configuration

At the top of `n2k_compass_display.ino`:

```cpp
#define CAN_TX_PIN GPIO_NUM_20   // VERIFY
#define CAN_RX_PIN GPIO_NUM_19   // VERIFY

const uint8_t ENGINE_INST = 0;
const uint8_t HOUSE_BATT  = 0;
const uint8_t START_BATT  = 1;
```

- **CAN pins:** these are placeholders. Take the real pins from Waveshare's 4.3B TWAI/CAN example or the schematic. If the board multiplexes CAN with USB through the IO expander, switch it to CAN in `setup()` the way Waveshare's demo does.
- **Instances:** match these to your engine and battery monitor. A bus monitor (Actisense NMEA Reader, or `candump` on a Pi) shows what's in use.

---

## Supported PGNs

| PGN | Name | Used for |
|---|---|---|
| 126992 | System Time | Day/night calculation |
| 127250 | Vessel Heading | Heading (true or magnetic), variation |
| 127258 | Magnetic Variation | Magnetic to true conversion |
| 127488 | Engine Parameters, Rapid | RPM |
| 127489 | Engine Parameters, Dynamic | Coolant temp, oil pressure, hours |
| 127506 | DC Detailed Status | House state of charge |
| 127508 | Battery Status | House V/A, start V |
| 128259 | Speed (water referenced) | Boat speed (STW) |
| 128267 | Water Depth | Depth (+ transducer offset) |
| 129025 | Position, Rapid | Lat/lon for sun calculation |
| 129026 | COG & SOG, Rapid | COG marker, SOG fallback |
| 130306 | Wind Data | Apparent wind; true (water-referenced) if sent |
| 130310 | Environmental Parameters | Water and air temp |
| 130312 / 130316 | Temperature / Extended | Sea (0), outside (1), engine room (3), refrigeration (7) |

To add a value: add a `Val`, parse its PGN in `HandleN2k()`, and display it in `refreshUi()`.

---

## How it works

### Data flow

```
NMEA 2000 backbone ──CAN 250k──▶ TWAI driver ──▶ NMEA2000 library (fast-packet, parsing)
                                                        │
                                                 HandleN2k() → Val structs (SI units + timestamp)
                                                        │
                                   lv_timer every 1000/500/250/100 ms → refreshUi()
```

- `loop()` calls `NMEA2000.ParseMessages()` continuously, so data is always read at the bus rate.
- The **update rate** setting only controls how often the screen redraws.
- Each `Val` stores a timestamp. Anything older than 5 s displays `--`.

### True wind

If 130306 arrives with reference *True (water referenced)*, it's used directly. Otherwise:

```
x = AWS·cos(AWA) − BSP
y = AWS·sin(AWA)
TWS = √(x² + y²)
TWA = atan2(y, x)     (+ starboard, − port)
```

BSP is speed through water, or SOG if there's no log. True wind direction on the compass is heading + TWA.

### Day/night

Auto mode computes solar elevation from position (129025) and system time (126992), using a low-precision solar ephemeris accurate to well under a degree.

- It goes **dark** when the sun is more than 3° below the horizon.
- It goes back to **light** when the sun rises above 0°.

The gap between those two thresholds stops it flickering at dusk. Before time and position arrive, it keeps whatever theme is current.

### Units

Values are stored in SI units as they come off the bus and converted at display time:

- Speed: knots
- Depth: feet
- Temperatures: °F
- Oil pressure: psi
- Engine hours: hours

Change the scale factors in `refreshUi()` for metric.

---

## Troubleshooting

| Symptom | Check |
|---|---|
| `CAN open failed` on serial | CAN pins, USB/CAN mux select on the IO expander |
| Bus status shows 0 msg/s | CAN-H/L swapped, no backbone power, termination, wrong pins |
| Some tiles always `--` | That PGN isn't on your bus, or a different instance/source type is used. Use a bus monitor to see what's sent. |
| TWA/TWS `--` | No wind instrument, or no boat speed (STW or SOG) to compute true wind |
| Heading shows **M** | No true heading and no variation (127258) on the bus |
| Theme never switches in Auto | No 126992 system time or 129025 position on the bus |
| Compile error on `N2kWind_Apparent` | Older NMEA2000 library: update it, or use `N2kWind_Apprent` |
| Compile error on `ParseN2kDCStatus` | Older NMEA2000 library without the capacity field: update it |
| Numbers show `f` or are blank | `LV_SPRINTF_CUSTOM` not set to 1 |
| Compile error `'Tile' does not name a type` | Old sketch without `types.h` (the IDE's auto-prototypes need it) |
| Upload stuck at `Connecting...` / "Invalid head of packet" | Not in download mode. Hold BOOT while plugging in, then upload. |
| Upload OK but Serial Monitor blank | Wrong socket for the CDC setting. Use the **UART** socket with CDC **Disabled**; close other monitors. |
| Backlight on, screen black | PSRAM not set to **OPI** |
| Reboot loop: "Cache disabled but cached memory region accessed" | RGB bounce buffer plus a flash write. Set `bounce_buffer_size_px = 0`. |
| Same crash after re-upload | The IDE built a different copy of the sketch. Check whether the `ELF file SHA256` line changed; use Sketch → Show Sketch Folder. |
| Screen drifts or tears | Keep Waveshare's RGB bounce-buffer config; try a lower update rate |

---

## Repository layout

```
n2k_compass_display/
  n2k_compass_display.ino     Main sketch (NMEA 2000, no WiFi)
  font_big_72.c               (generated, see tools/make_fonts.sh)
  font_huge_110.c             (generated)
extras/
  signalk_compass_display/    Same UI, but reads from a Signal K server over WiFi
tools/
  make_fonts.sh               Generates the large digit fonts
```

### Original Waveshare 4.3 (WiFi / Signal K), tested

Branch **`waveshare-4.3-signalk`** has `signalk_display_43/`, a complete build for the original 4.3 that has been tested on hardware:
- its own RGB panel, GT911 touch, and CH422G drivers
- an on-screen Setup tab for WiFi and Signal K settings
- a step-by-step `PROGRAMMING.md`

### Signal K variant

`extras/signalk_compass_display` has the same UI, but subscribes to a Signal K server (for example OpenPlotter on a Raspberry Pi) over WiFi at 2 Hz. It's an alternative to the CAN version, not something to run alongside it. Set the WiFi and server details at the top of the sketch, and turn on "Allow Readonly Access" in Signal K's security settings.

---

## Ideas / roadmap

- [ ] Verify CAN pins and the USB/CAN mux on real hardware
- [ ] Red-on-black night palette option
- [ ] Damping setting (exponential smoothing for speed, wind, and depth)
- [ ] Depth and shallow-water alarm with a buzzer
- [ ] Metric/imperial toggle in Settings
- [ ] Larger 7" build (Waveshare ESP32-S3-Touch-LCD-7B) with a sunlight-readable panel
- [ ] Isolated CAN transceiver and proper N2K connector on a carrier board
