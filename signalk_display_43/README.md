# Signal K display — Waveshare ESP32-S3-Touch-LCD-4.3 (WiFi)

The compass display running on the **Waveshare ESP32-S3-Touch-LCD-4.3** (the original, not the 4.3B). It reads data from a Signal K server over WiFi.

This sketch is self-contained. It drives the RGB panel (ESP-IDF `esp_lcd`), the GT911 touch controller, and the CH422G IO expander directly, so you don't need any Waveshare demo code or Waveshare libraries.

- **Signal K server:** `192.168.50.121:3000`, set in the sketch
- **Update rate:** 2 Hz
- **Tabs:**
  - **Boat:** speed (STW, or SOG when there's no log), TWS, TWA, depth, and the compass. The compass uses heading, or COG when there's no compass on the boat.
  - **Electrical:** House, Solar, and OpenPlotter volts and amps (INA3221)
  - **Engine:** RPM, coolant temperature, oil pressure, hours
  - **Temperature:** air °F, humidity %, pressure mbar (BME280), and water °F
- **Day/night:** worked out from the sun's height, using GPS position and time from Signal K
- **Display mode:** tap the compass to cycle Auto → Day → Night
- **Setup tab:** WiFi name and password (with network scan), plus Signal K host and port, entered on screen and saved to flash

> **Status:** tested on hardware. It boots, connects over WiFi, and streams from Signal K.
>
> **📘 Step-by-step programming guide: [PROGRAMMING.md](PROGRAMMING.md)**. Always program through the USB-C port labeled **UART**, with **USB CDC On Boot: Disabled** and **PSRAM: OPI PSRAM**.

## 1. Arduino IDE setup (one time)

1. **Board package:** Boards Manager → **esp32 by Espressif Systems**, version **3.0.x or 3.1.x**.
2. **Libraries** (Library Manager):

   | Library | Version |
   |---|---|
   | **lvgl** | **8.4.0**. Pick 8.4.0 from the version dropdown, *not* 9.x. |
   | **ArduinoJson** (Benoit Blanchon) | 7.x |
   | **WebSockets** (Markus Sattler) | 2.4+ |

3. **lv_conf.h:** copy `lv_conf.h` from this folder to `<sketchbook>\libraries\lv_conf.h`. Find the sketchbook folder in File → Preferences; with OneDrive it's `OneDrive\Documents\Arduino`.
   It goes *next to* the `lvgl` folder, not inside it.

## 2. Board settings (Tools menu)

| Setting | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| USB CDC On Boot | **Disabled** (use the **UART** USB-C port) |
| Flash Size | 8MB |
| Partition Scheme | 8M with spiffs (3MB APP/1.5MB SPIFFS) |
| PSRAM | **OPI PSRAM** |
| Port | COM port of the **UART** USB-C socket |

## 3. Upload and configure

1. Plug into the USB-C port labeled **UART**. Set **Tools → USB CDC On Boot → Disabled** so Serial Monitor output arrives on that port.
2. Click **Upload**. If it can't connect, unplug the board, hold **BOOT**, plug it back in, release BOOT, and upload again. Press **RESET** afterwards.
3. On first start the display opens on the **Setup** tab:
   - Tap **Scan** and pick your WiFi network, or type the name.
   - Enter the password, and the Signal K host and port (`192.168.50.121`, `3000` by default).
   - Tap **Save & connect**. The status line shows the WiFi IP and whether Signal K is connected.

   Settings are saved to flash and survive power cycles. Change them at any time on the **Setup** tab.
4. Serial Monitor at 115200 baud shows each startup step:

   ```
   Signal K display starting
   GT911 at 0x5D
   PSRAM: found, 8383388 bytes free
   Panel started, backlight on
   LVGL started
   UI built
   Starting WiFi
   Setup done
   WiFi up  IP 192.168.50.x  RSSI -56
   Signal K connected
   ```

### Display tuning

- `DISPLAY_TEST 1` shows color bars for 2 s at startup. Set it to `0` once you're happy.
- `PCLK_HZ` (default 14 MHz) sets the pixel clock. If the picture glitches while WiFi is busy, try 12 MHz. If it flickers, try 16 MHz.
- `USE_BOUNCE_BUFFER` is off on purpose. With it on, the chip crashes when WiFi or settings write to flash ("Cache disabled but cached memory region accessed").

## 4. Signal K server settings

- **Security → "Allow Readonly Access"** must be on. Otherwise the display connects but receives nothing.
- **True wind:** install the **signalk-derived-data** plugin if your instruments only send apparent wind. Enable its true wind and sun calculations.
- **Path names:** check the **Data Browser** for your battery, engine, and depth paths, and edit them near the top of the sketch:

  ```cpp
  #define BATT_HOUSE "electrical.batteries.House"
  #define BATT_SOLAR "electrical.batteries.Solar"
  #define BATT_PI    "electrical.batteries.Open_Plotter"
  #define ENGINE     "propulsion.port"
  #define DEPTH_PATH "environment.depth.belowTransducer"
  ```

## Troubleshooting

| Symptom | Fix |
|---|---|
| Compile error mentioning `lv_conf.h` or `LV_` | `lv_conf.h` isn't in `Documents\Arduino\libraries\`, or LVGL 9 is installed: switch to 8.4.0 |
| Black screen, serial OK | PSRAM not set to **OPI PSRAM** |
| Picture shifts or tears when WiFi is active | Expected now and then on the S3. Bounce buffers are on; try a stronger WiFi signal. |
| Touch does nothing | Check the serial line `GT911 at 0x..`; the address is detected at boot |
| `WiFi down` forever | SSID or password wrong, or a 5 GHz-only network (the ESP32 needs 2.4 GHz) |
| WiFi up, no `Signal K connected` | Wrong IP or port, or the Signal K server isn't running |
| Connected, but tiles show `--` | Readonly access is off, or your path names differ (see the Data Browser) |
| Numbers look small | Built-in fonts top out at 48 pt. See the main README for generating 72/110 pt fonts, then set `USE_CUSTOM_FONTS 1`. |

## Hardware notes (4.3, non-B)

- **RGB panel:** 800×480 at 16 MHz pixel clock, 16-bit (RGB565).
  - DE 5, VSYNC 3, HSYNC 46, PCLK 7
  - B: 14, 38, 18, 17, 10
  - G: 39, 0, 45, 48, 47, 21
  - R: 1, 2, 42, 41, 40
- **I²C:** SDA 8, SCL 9.
- **GT911 touch:** INT on GPIO 4. Its reset is on the expander.
- **CH422G expander** (addresses 0x24 and 0x38):
  - EXIO1: touch reset
  - EXIO2: backlight
  - EXIO3: LCD reset
  - EXIO5: USB/CAN select
