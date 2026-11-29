# Lessons learned: programming Waveshare ESP32-S3 RGB displays

These notes come from bringing up the original **Waveshare ESP32-S3-Touch-LCD-4.3** on 2026-11-28, using Arduino IDE 2.3 on Windows, ESP32 core 3.x, and LVGL 8.4. They apply equally to the **4.3B** (the NMEA 2000 build on `main`) and the other Waveshare ESP32-S3 RGB boards (5", 7").

The main build (`marine_display/`) uses all of these fixes. The first tested 4.3 build is kept on branch **`waveshare-4.3-signalk`**.

---

## 1. Use the UART USB-C socket, with USB CDC On Boot = Disabled

These boards have two USB-C sockets:

| Socket | Connects to | Serial Monitor needs |
|---|---|---|
| **UART** | CH343 USB-serial chip → ESP32 UART0, with an auto-reset/download circuit | **USB CDC On Boot: Disabled** |
| **USB** | The ESP32-S3's native USB (GPIO 19/20) | **USB CDC On Boot: Enabled** |

**Use UART.** Its COM port never disappears, auto-download works, and it doesn't depend on the program. The native USB port has three catches:

- `Serial` only goes there when CDC is Enabled.
- It re-enumerates on every reset, so the Serial Monitor often has to be re-selected.
- On these boards GPIO 19/20 are switched between **USB and CAN** by the CH422G expander (EXIO5: low = USB, high = CAN). Selecting CAN disconnects that port entirely.

**Symptom of a mismatch:** the upload works, but the Serial Monitor is blank. Or you see only the `ESP-ROM...` boot lines (UART socket, but the sketch was built with CDC Enabled).

## 2. PSRAM must be "OPI PSRAM"

The 4.3 (ESP32-S3**N8R8**) and 4.3B have **octal** PSRAM, and the RGB frame buffer lives there. With PSRAM set to **QSPI** or **Disabled**, the board boots and the backlight comes on, but the screen stays black.

The esptool output confirms the PSRAM size: `Features: WiFi, BLE, Embedded PSRAM 8MB`.

## 3. Partition scheme needs at least a 3 MB app

LVGL + WiFi + JSON comes to about 1.5 MB, which doesn't fit the default 1.2 MB app partition.

- **8 MB flash (4.3):** *8M with spiffs (3MB APP/1.5MB SPIFFS)*
- **16 MB flash (4.3B):** *16M Flash (3MB APP/9.9MB FATFS)*

Not every scheme appears in every board/core combination. Pick any one with "3MB APP" and set Flash Size to match.

## 4. RGB bounce buffer + any flash write = crash

```
Guru Meditation Error: Core 1 panic'ed (Cache disabled but cached memory region accessed)
```

- **The crash:** the register dump showed a ROM `memcpy` of **0x3E80 bytes** (800 px × 10 lines × 2 B, the bounce buffer) from a **PSRAM address**, called from the LCD interrupt. It happened immediately after `UI built`, as WiFi started.
- **The cause:** writing flash disables the cache, which also makes PSRAM unreachable. The bounce buffer interrupt keeps copying from PSRAM regardless. WiFi writes its config and calibration to NVS at start-up; `Preferences` writes too.
- **The fix:** set `bounce_buffer_size_px = 0`, so the LCD DMA reads the frame buffer straight from PSRAM. Also call `WiFi.persistent(false)` before `WiFi.begin()`. (The proper ESP-IDF fix, `CONFIG_LCD_RGB_ISR_IRAM_SAFE`, can't be set from Arduino IDE.)
- **The trade-off:** small occasional glitches when WiFi is busy, from PSRAM bandwidth contention. Lowering the pixel clock (16 → 14 MHz, or 12 MHz) reduces them.

## 5. Getting into download mode

If the upload stops at `Connecting......` or fails with *"Invalid head of packet (0x08)"*, use one of these:

- **Most reliable:** unplug, **hold BOOT**, plug in, release BOOT. The screen stays black. Upload immediately, then press RESET.
- **Hold BOOT, tap RESET, release BOOT.** The timing matters: if the old program starts, BOOT wasn't held through the reset.
- Dropping Upload Speed to 115200 helps on poor cables or hubs.

## 6. Serial Monitor gotchas

- **Only one program can use a COM port.** Two Arduino IDE windows each with a Serial Monitor on the same port means one of them sees nothing. Close extras.
- Each Arduino window keeps its **own** Tools settings and port.
- Press **RESET** after opening the monitor to catch start-up messages. The sketch waits 1.5 s at start for this.

## 7. "Is the new code actually on the board?"

Every crash dump prints `ELF file SHA256: xxxxxxxxx`. If it's the **same** after a re-upload, the IDE built a different copy of the sketch. With OneDrive, it's easy to end up with several copies. Use **Sketch → Show Sketch Folder** to see which one is being built.

## 8. Arduino IDE auto-prototypes break custom types

The IDE inserts prototypes for every function near the top of the `.ino`. A function taking a struct declared further down fails with:

```
error: 'Tile' does not name a type
```

**Fix:** put shared structs in a header (`types.h`) that's included at the top.

## 9. `lv_conf.h` location (LVGL 8)

`lv_conf.h` goes in `<sketchbook>\libraries\lv_conf.h`, **next to** the `lvgl` folder. The sketchbook is shown in File → Preferences. With OneDrive it's `C:\Users\<you>\OneDrive\Documents\Arduino`, not `Documents\Arduino`.

The settings this project needs:

```c
#define LV_COLOR_DEPTH 16
#define LV_MEM_CUSTOM 1            // use malloc (PSRAM-backed)
#define LV_TICK_CUSTOM 1           // millis()
#define LV_SPRINTF_CUSTOM 1        // %f in lv_label_set_text_fmt
#define LV_FONT_MONTSERRAT_20 1    // plus 22, 28, 48
```

Install **lvgl 8.4.0** specifically. The sketches use the LVGL 8 API and don't compile against 9.x.

## 10. One library version at a time

Arduino IDE's Library Manager and Boards Manager install a single version globally. To keep LVGL 8 for this project and LVGL 9 elsewhere, either:

- use a separate sketchbook folder per project (File → Preferences → Sketchbook location), or
- use PlatformIO, which pins `lib_deps` per project.

## 11. Pin map that works (original 4.3)

From Waveshare's docs, and confirmed on hardware:

| Function | GPIO |
|---|---|
| RGB data B3–B7 | 14, 38, 18, 17, 10 |
| RGB data G2–G7 | 39, 0, 45, 48, 47, 21 |
| RGB data R3–R7 | 1, 2, 42, 41, 40 |
| DE / VSYNC / HSYNC / PCLK | 5 / 3 / 46 / 7 |
| I²C SDA / SCL (touch + expander) | 8 / 9 |
| GT911 INT | 4 (held low during reset → address 0x5D) |
| CH422G | 0x24 (mode, write 0x01), 0x38 (outputs) |
| EXIO1 / 2 / 3 / 5 | touch reset / backlight / LCD reset / USB-CAN select |

**Panel timing:** 800×480, RGB565, HSYNC 4/8/8 and VSYNC 4/8/8 (pulse / back porch / front porch), PCLK on the falling edge, 14–16 MHz.

## 12. Quick bring-up checklist

1. Run a **serial counter sketch** first (prints 1–10). It proves the port, the CDC setting, and the upload path before the display is involved.
2. **Color-bar test** straight to the panel (`DISPLAY_TEST 1` in `marine_display`). It proves PSRAM, pins, and timing before LVGL.
3. Then LVGL, then WiFi, then data, with a `Serial.println` at each stage so a crash points at the step that failed.

## Signal K didn't reconnect after the server was power-cycled

**Symptom:** Setup said "Signal K connected", but no data came in until the display was reset.

**Cause:** when the Pi loses power, it never sends a TCP close. The ESP32's socket stays half-open, and `WebSocketsClient` only reconnects when it sees the socket close, so it waits forever. A second problem: while the server is down, each reconnect attempt blocks in `connect()` for up to 5 s (`WEBSOCKETS_TCP_TIMEOUT`). If that runs in `loop()`, the UI freezes.

**Fix:**
- `ws.enableHeartbeat(5000, 3000, 2)` pings every 5 s and drops the link after two missed pongs. Signal K answers pings automatically.
- A watchdog forces `ws.disconnect()` if the link has been connected for 15 s with no frames.
- The WebSocket runs in its own FreeRTOS task on core 0, so blocking connects never touch the UI. A mutex guards the shared readings.
- `ws.sendPing()` on every connect, so the heartbeat state starts fresh. The library only resets its pong counters in `begin()`.
- Setup status and the bar icon now report "data flowing" separately from "connected".
