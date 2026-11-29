# Programming the Waveshare ESP32-S3-Touch-LCD-4.3 / 4.3B

A step-by-step guide to building and uploading `marine_display` from **Arduino IDE 2.x on Windows**. It covers one-time setup, every upload, and the problems you're most likely to hit.

> **Always use the USB-C port labeled `UART`** for uploading and for the Serial Monitor. Leave the port labeled `USB` unused.

---

## 1. One-time setup

### 1.1 Install Arduino IDE

Download **Arduino IDE 2.x** for Windows from arduino.cc/en/software and install it.

### 1.2 Add ESP32 support

1. **File → Preferences → Additional boards manager URLs**, add:
   ```
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```
2. **Tools → Board → Boards Manager**, search **esp32**, and install **esp32 by Espressif Systems**, version **3.0.x or 3.1.x**.

### 1.3 Install libraries

**Tools → Manage Libraries**, then install:

| Library | Version | Note |
|---|---|---|
| **lvgl** | **8.4.0** | Pick 8.4.0 in the version dropdown. **Not 9.x.** |
| **ArduinoJson** (Benoit Blanchon) | 7.x | |
| **WebSockets** (Markus Sattler) | 2.4 or later | |
| **NMEA2000** (Timo Lappalainen) | latest | NMEA 2000 / CAN source |

### 1.4 Put the sketch and `lv_conf.h` in place

1. Find your sketchbook folder: **File → Preferences → Sketchbook location**.
   On this PC it's `C:\Users\hkyms\OneDrive\Documents\Arduino`. OneDrive moves it from the usual `Documents\Arduino`.
2. Copy the `marine_display` folder into the sketchbook folder:
   ```
   <sketchbook>\marine_display\marine_display.ino
   <sketchbook>\marine_display\lv_conf.h
   <sketchbook>\marine_display\font_d150.c   (and font_d120/d96/d75/d60.c)
   ```
   Copy the whole folder. The five `font_d*.c` files are the big-number fonts, and the IDE compiles them automatically. If any are missing you'll get `undefined reference to font_d150` (or a similar name) at link time.
3. **Copy `lv_conf.h` into the libraries folder too.** It must sit next to the `lvgl` folder, not inside it:
   ```
   <sketchbook>\libraries\lv_conf.h
   <sketchbook>\libraries\lvgl\
   ```

---

## 2. Pick your board in the sketch

Near the top of `marine_display.ino`:

```cpp
#define BOARD_43B 0          // 0 = original ESP32-S3-Touch-LCD-4.3, 1 = 4.3B
```

The display and touch pins are the same on both boards. Only the CAN pins differ:
- **4.3:** GPIO 20/19, shared with the native USB port through the expander.
- **4.3B:** GPIO 15/16.

## 3. Board settings (Tools menu)

Set these once. Arduino IDE remembers them **per window**, so check them again if you open the sketch in a new window.

| Setting | Value | Why |
|---|---|---|
| Board | **ESP32S3 Dev Module** | |
| Port | the COM port of the **UART** socket | see section 3 |
| USB CDC On Boot | **Disabled** | sends `Serial` output to the UART socket |
| CPU Frequency | 240 MHz | default |
| Flash Size | **8MB** on the 4.3, **16MB** on the 4.3B | |
| Partition Scheme | **8M with spiffs (3MB APP/1.5MB SPIFFS)** (4.3) or **16M Flash (3MB APP/9.9MB FATFS)** (4.3B) | the sketch is about 1.6 MB, too big for the default |
| PSRAM | **OPI PSRAM** | the 4.3 has 8 MB *octal* PSRAM. QSPI or Disabled gives a black screen. |
| Upload Speed | 921600 (drop to 115200 if uploads fail) | |
| Upload Mode | UART0 / Hardware CDC | default |

---

## 4. Finding the COM port

1. Unplug the board and note the ports listed under **Tools → Port**.
2. Plug the cable into the **UART** socket. The new port that appears is the board.
3. Optional check in Device Manager (right-click Start): under **Ports (COM & LPT)** it appears as a CH343 / USB-SERIAL device.

If no new port appears, try a different cable (some are charge-only), or install the WCH **CH343** driver.

---

## 5. Uploading

1. Open `marine_display.ino` (**File → Open**).
2. Check `BOARD_43B` (section 2) and the Tools settings (section 3).
3. Click **Upload** (→). The first build takes a few minutes because LVGL is large.
4. A successful upload ends with:
   ```
   Writing at 0x... (100 %)
   Hash of data verified.
   Hard resetting with RTC WDT...
   ```
5. Press **RESET** on the board to start the program.

### If it stops at `Connecting......` or says "Invalid head of packet"

Put the board in download mode by hand:

1. Unplug the USB cable.
2. **Hold BOOT**.
3. Plug the cable back in while holding BOOT.
4. Release BOOT after a second.

The screen stays black, which means it's in download mode. Click **Upload** straight away, then press **RESET** when it finishes.

Holding BOOT and tapping RESET also works, but the timing is fussier. If the old program starts, BOOT wasn't held long enough.

---

## 6. Serial Monitor

1. **Tools → Serial Monitor**, set to **115200 baud**.
2. Press **RESET**. A healthy start looks like this:
   ```
   ESP-ROM:esp32s3-20210327
   ...
   Signal K display starting
   GT911 at 0x5D
   PSRAM: found, 8383388 bytes free
   Panel started, backlight on
   LVGL started
   UI built
   Starting WiFi
   Setup done
   WiFi up  IP 192.168.50.92  RSSI -56
   Signal K connected
   ```

**Only one program can use a COM port at a time.** Close any other Arduino IDE window that has a Serial Monitor on the same port, and any other serial terminal.

---

## 7. First-time configuration on the display

Tap the **gear** button on the bottom bar to open **Setup**. On first start with WiFi selected and no network saved, Setup opens by itself.

1. **Source:** choose **WiFi / Signal K** or **NMEA 2000 / CAN**.
2. For **WiFi / Signal K**:
   - Tap **Scan** and pick your network, or type the name. Enter the password.
   - Tap **Save** to connect.
   - Tap **Find** to locate the Signal K server automatically (mDNS). Or type the host and port (`192.168.50.121`, `3000`). Then tap **Save** again.
3. For **NMEA 2000 / CAN**, tap **Save**. The display restarts and listens on the backbone. It never transmits.
4. **Update** (1, 2, 4 or 10 Hz) and **Theme** (Auto, Day, Night) take effect immediately.
5. Close Setup with ✕.

Changing the source restarts the display. The status line shows WiFi/Signal K state, or NMEA 2000 messages per second. Everything is saved in flash.

On the Signal K server, turn on **Security → Allow Readonly Access**.

**Using the display:**
- Swipe left or right to change pages. The pages wrap around: Boat → Electrical → Engine → Temperature → Boat. Tapping the page name on the bottom bar also moves to the next page.
- Tap the compass to cycle the theme.

## 8. Troubleshooting

| What you see | Cause | Fix |
|---|---|---|
| Compile error `'Val'/'Tile' does not name a type` | Old copy of the sketch | Use the current `marine_display.ino`, which defines these near the top |
| Link error `undefined reference to font_d150` | Font .c files not copied | Copy all `font_d*.c` files into the sketch folder |
| Compile error about `lv_conf.h` or `LV_...` | `lv_conf.h` not in `<sketchbook>\libraries\`, or LVGL 9 installed | Copy `lv_conf.h` there and install lvgl **8.4.0** |
| Upload stuck at `Connecting...` | Board not in download mode | Use the BOOT procedure in section 4 |
| Upload OK, Serial Monitor blank | **USB CDC On Boot** doesn't match the socket, or another window holds the port | UART socket + CDC **Disabled**; close other monitors; press RESET |
| Serial Monitor shows only `ESP-ROM...` lines | Program built with CDC **Enabled** | Set CDC **Disabled** and upload again |
| Backlight on, screen black | PSRAM set to QSPI or Disabled | **PSRAM → OPI PSRAM** |
| Reboot loop: `Cache disabled but cached memory region accessed` | Display bounce buffer reading PSRAM while flash is busy | Keep `USE_BOUNCE_BUFFER 0` (default) |
| Same crash log after re-uploading | The IDE built a different copy of the sketch | Compare the `ELF file SHA256` line: it changes when new code is loaded. Use **Sketch → Show Sketch Folder** to see which folder is built. |
| Small screen glitches while WiFi is busy | PSRAM bandwidth shared between the display and WiFi | Lower `PCLK_HZ` to 12 MHz |
| WiFi never connects | Wrong password, or a 5 GHz-only network | Re-enter on the Setup tab; the ESP32 needs 2.4 GHz |
| WiFi up, Signal K not connected | Wrong host or port, or the server is down | Check the Setup tab and that `http://<host>:3000` opens in a browser |
| Connected, tiles show `--` | Readonly access off, or path names differ | Enable readonly access; check path names in the Signal K Data Browser and edit the `#define`s at the top of the sketch |

---

## 9. Options at the top of the sketch

| Define | Default | What it does |
|---|---|---|
| `DISPLAY_TEST` | `0` | `1` shows red/green/blue/white/black bars for 2 s at startup, a quick panel check |
| `USE_BOUNCE_BUFFER` | `0` | Leave at 0. With it on, the chip crashes when WiFi or settings write to flash. |
| `PCLK_HZ` | 14 MHz | Panel pixel clock. Lower it to reduce glitches; raise it if the picture flickers. |

| `BOARD_43B` | `0` | `1` for the 4.3B (CAN on GPIO 15/16) |
| `DEFAULT_HOST` / `DEFAULT_PORT` | `192.168.50.121` / `3000` | Used until settings are saved in Setup |
| `BATT_NAME[]`, `SK_BATT1..3`, `N2K_BATT_INST[]` | House / Solar / Pi | Battery labels, Signal K paths, and NMEA 2000 instances |
| `SK_ENGINE`, `SK_DEPTH`, `N2K_ENGINE_INST` | `propulsion.port`, `belowTransducer`, `0` | Engine and depth sources |
