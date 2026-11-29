// Signal K compass display -- Waveshare ESP32-S3-Touch-LCD-4.3 (800x480), standalone
//
// Pages (bottom tabs): Boat | Electrical | Engine | Temperature
// Data:  Signal K server over WiFi (WebSocket), 2 Hz
// Theme: light by day, dark at night (Signal K sun state or GPS time).
//        Tap the compass to cycle Auto -> Day -> Night.
//
// Self-contained: drives the RGB panel (esp_lcd), GT911 touch and CH422G expander
// directly -- no Waveshare demo code needed.
//
// Arduino IDE setup (see README in this folder):
//   Board package : esp32 by Espressif Systems 3.0.x or 3.1.x
//   Board         : ESP32S3 Dev Module
//   Flash Size 8MB (or 16MB), PSRAM: "OPI PSRAM", Partition: "Huge APP (3MB No OTA)"
//   USB CDC On Boot: Enabled
//   Libraries     : lvgl 8.4.0 (NOT 9.x), ArduinoJson 7.x, WebSockets (Markus Sattler)
//   Copy lv_conf.h from this folder to Documents\Arduino\libraries\lv_conf.h

#include <WiFi.h>
#include <Preferences.h>
#include <Wire.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <lvgl.h>
#include "types.h"
#include <math.h>
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"

#define USE_CUSTOM_FONTS 0
#define DISPLAY_TEST 1      // color bars for 2 s at startup (set 0 once the display works)
#define USE_BOUNCE_BUFFER 0 // 1 = steadier picture under heavy WiFi, but can crash when flash is written
#if USE_CUSTOM_FONTS
LV_FONT_DECLARE(font_big_72);
LV_FONT_DECLARE(font_huge_110);
#define FONT_BIG  (&font_big_72)
#define FONT_HUGE (&font_huge_110)
#else
#define FONT_BIG  (&lv_font_montserrat_48)
#define FONT_HUGE (&lv_font_montserrat_48)
#endif

// ======================= CONFIG =======================
// Defaults only -- change these on the Setup tab; they're saved to flash.
const char* DEFAULT_SSID = "";
const char* DEFAULT_PASS = "";
const char* DEFAULT_HOST = "192.168.50.121";   // Signal K server
const uint16_t DEFAULT_PORT = 3000;
const uint32_t PCLK_HZ = 14 * 1000 * 1000;     // pixel clock; lower = fewer glitches while WiFi is busy

// Active settings (loaded from flash in setup())
char cfgSsid[33] = "", cfgPass[65] = "", cfgHost[64] = "";
uint16_t cfgPort = 3000;
bool skConnected = false;
Preferences prefs;

const uint16_t UPDATE_MS = 500;         // 2 Hz from Signal K
const int  UTC_OFFSET_H  = -8;          // fallback day/night from GPS time (PST)
const int  DAY_START_H   = 7, DAY_END_H = 18;

// Signal K paths that vary boat to boat -- check the Data Browser and edit
#define BATT_HOUSE "electrical.batteries.House"          // INA3221 channels on this boat
#define BATT_SOLAR "electrical.batteries.Solar"
#define BATT_PI    "electrical.batteries.Open_Plotter"
#define ENGINE     "propulsion.port"    // N2K engine instance 0 often appears as "port"
#define DEPTH_PATH "environment.depth.belowTransducer"

// ======================= DATA =======================
// struct Val is defined in types.h

Val hdgT, hdgM, stw, sog, cogT, tws, twa, depth;
Val houseV, houseA, solarV, solarA, piV, piA;
Val rpmHz, coolantK, oilPa, runS;
Val waterK, airK, humidity, pressurePa;

struct Sub { const char* path; Val* val; };
Sub subs[] = {
  {"navigation.headingTrue", &hdgT},
  {"navigation.headingMagnetic", &hdgM},
  {"navigation.speedThroughWater", &stw},
  {"navigation.speedOverGround", &sog},
  {"navigation.courseOverGroundTrue", &cogT},
  {"environment.wind.speedTrue", &tws},
  {"environment.wind.angleTrueWater", &twa},
  {DEPTH_PATH, &depth},
  {BATT_HOUSE ".voltage", &houseV},
  {BATT_HOUSE ".current", &houseA},
  {BATT_SOLAR ".voltage", &solarV},
  {BATT_SOLAR ".current", &solarA},
  {BATT_PI ".voltage", &piV},
  {BATT_PI ".current", &piA},
  {ENGINE ".revolutions", &rpmHz},
  {ENGINE ".temperature", &coolantK},
  {ENGINE ".oilPressure", &oilPa},
  {ENGINE ".runTime", &runS},
  {"environment.water.temperature", &waterK},
  {"environment.outside.temperature", &airK},
  {"environment.inside.relativeHumidity", &humidity},   // ratio 0..1
  {"environment.outside.pressure", &pressurePa},
};
const int NSUBS = sizeof(subs) / sizeof(subs[0]);

// day/night inputs
char sunState[12] = "";  uint32_t sunT = 0;   // environment.sun (signalk-derived-data)
int  gpsHourUtc = -1;    uint32_t gpsT = 0;   // navigation.datetime
double gpsUnix = NAN;                         // full GPS time (seconds since 1970)
double posLat = NAN, posLon = NAN; uint32_t posT = 0;   // navigation.position

WebSocketsClient ws;

// ======================= SIGNAL K =======================
void subscribe() {
  JsonDocument doc;
  doc["context"] = "vessels.self";
  JsonArray arr = doc["subscribe"].to<JsonArray>();
  for (int i = 0; i < NSUBS; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["path"] = subs[i].path; o["period"] = UPDATE_MS; o["policy"] = "fixed";
  }
  for (const char* p : {"environment.sun", "navigation.datetime", "navigation.position"}) {
    JsonObject o = arr.add<JsonObject>();
    o["path"] = p; o["period"] = 60000; o["policy"] = "fixed";
  }
  String s; serializeJson(doc, s);
  ws.sendTXT(s);
}

// days since 1970-01-01 for a civil date (Howard Hinnant's algorithm)
long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097L + (long)doe - 719468L;
}

// sun elevation (degrees) from position + UTC time, low-precision ephemeris
double sunElevationDeg(double latDeg, double lonDeg, double unixSec) {
  const double D2R = M_PI / 180;
  double d = unixSec / 86400.0 - 10957.5;                 // days since J2000
  double g = fmod(357.529 + 0.98560028 * d, 360) * D2R;
  double q = fmod(280.459 + 0.98564736 * d, 360);
  double L = (q + 1.915 * sin(g) + 0.020 * sin(2 * g)) * D2R;
  double e = (23.439 - 0.00000036 * d) * D2R;
  double ra = atan2(cos(e) * sin(L), cos(L));
  double dec = asin(sin(e) * sin(L));
  double gmst = fmod(18.697374558 + 24.06570982441908 * d, 24);
  double ha = (gmst * 15 + lonDeg) * D2R - ra;
  double la = latDeg * D2R;
  return asin(sin(la) * sin(dec) + cos(la) * cos(dec) * cos(ha)) / D2R;
}

void handleDelta(uint8_t* payload, size_t len) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) return;
  JsonArray updates = doc["updates"];
  if (updates.isNull()) return;
  for (JsonObject u : updates) {
    for (JsonObject v : u["values"].as<JsonArray>()) {
      const char* p = v["path"];
      if (!p) continue;
      if (!strcmp(p, "environment.sun")) {
        strlcpy(sunState, v["value"] | "", sizeof sunState); sunT = millis(); continue;
      }
      if (!strcmp(p, "navigation.datetime")) {          // "2026-11-28T23:40:00.000Z"
        const char* s = v["value"] | "";
        int Y, M, D, h, m, sec;
        if (sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) == 6) {
          gpsHourUtc = h; gpsT = millis();
          gpsUnix = daysFromCivil(Y, M, D) * 86400.0 + h * 3600 + m * 60 + sec;
        }
        continue;
      }
      if (!strcmp(p, "navigation.position")) {
        JsonObject o = v["value"];
        if (!o.isNull() && o["latitude"].is<double>() && o["longitude"].is<double>()) {
          posLat = o["latitude"]; posLon = o["longitude"]; posT = millis();
        }
        continue;
      }
      if (!v["value"].is<double>()) continue;
      for (int i = 0; i < NSUBS; i++)
        if (!strcmp(p, subs[i].path)) { subs[i].val->v = v["value"]; subs[i].val->t = millis(); break; }
    }
  }
}

void wsEvent(WStype_t type, uint8_t* payload, size_t len) {
  if (type == WStype_CONNECTED) { skConnected = true; Serial.println("Signal K connected"); subscribe(); }
  else if (type == WStype_DISCONNECTED) { skConnected = false; Serial.println("Signal K disconnected"); }
  else if (type == WStype_TEXT) handleDelta(payload, len);
}

// ======================= THEME =======================
struct Theme { uint32_t screen, tile, title, value, unit, ring, tick, tabBar, tabOn; };
const Theme DARK  = {0x000000, 0x101820, 0x8AA4B8, 0xFFFFFF, 0x8AA4B8, 0x5A6B78, 0x8AA4B8, 0x161C22, 0x1F2830};
const Theme LIGHT = {0xE6EBEF, 0xFFFFFF, 0x5A6B78, 0x0B1620, 0x5A6B78, 0x9AA8B3, 0x5A6B78, 0xD5DCE2, 0xFFFFFF};
const Theme* th = &DARK;

enum Mode { AUTO, DAY, NIGHT } mode = AUTO;

bool isNightNow() {
  if (mode == DAY) return false;
  if (mode == NIGHT) return true;
  if (sunT && millis() - sunT < 15UL * 60 * 1000)   // trust the sun state if recent
    return strcmp(sunState, "day") && strcmp(sunState, "sunrise") && strcmp(sunState, "sunset");
  if (!isnan(gpsUnix) && !isnan(posLat) && millis() - gpsT < 3600000UL) {
    double now = gpsUnix + (millis() - gpsT) / 1000.0;
    double el = sunElevationDeg(posLat, posLon, now);
    return (th == &DARK) ? el < 0 : el < -3;        // hysteresis around sunset/sunrise
  }
  if (gpsHourUtc >= 0) {
    int h = ((gpsHourUtc + UTC_OFFSET_H) % 24 + 24) % 24;
    return h < DAY_START_H || h >= DAY_END_H;
  }
  return th == &DARK;                               // no info: keep current
}

// ======================= UI =======================
const lv_color_t RED = lv_color_hex(0xFF3B30), GREEN = lv_color_hex(0x34C759), AMBER = lv_color_hex(0xF5A623);

lv_obj_t* tv;
lv_obj_t* compass;
lv_obj_t *hdgLbl, *hdgSub;

// struct Tile is defined in types.h
Tile tiles[20]; int nTiles = 0;

// Boat page tiles
Tile *tBsp, *tTws, *tTwa, *tDep;
// 2x2 page tiles
Tile *tHV, *tHA, *tSolV, *tSolA, *tPiV, *tPiA, *tRpm, *tCool, *tOil, *tHrs, *tWat, *tAir, *tHum, *tPres;

Tile* addTile(lv_obj_t* page, int x, int y, int w, int h, const char* title,
              const char* unit, const lv_font_t* font) {
  Tile& t = tiles[nTiles++];
  t.box = lv_obj_create(page);
  lv_obj_set_pos(t.box, x, y); lv_obj_set_size(t.box, w, h);
  lv_obj_clear_flag(t.box, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_border_width(t.box, 0, 0);
  lv_obj_set_style_radius(t.box, 8, 0);
  lv_obj_set_style_pad_all(t.box, 10, 0);

  t.title = lv_label_create(t.box);
  lv_label_set_text(t.title, title);
  lv_obj_set_style_text_font(t.title, &lv_font_montserrat_20, 0);
  lv_obj_align(t.title, LV_ALIGN_TOP_LEFT, 0, 0);

  t.val = lv_label_create(t.box);
  lv_label_set_text(t.val, "--");
  lv_obj_set_style_text_font(t.val, font, 0);
  lv_obj_align(t.val, LV_ALIGN_CENTER, 0, 6);

  t.unit = lv_label_create(t.box);
  lv_label_set_text(t.unit, unit);
  lv_obj_set_style_text_font(t.unit, &lv_font_montserrat_22, 0);
  lv_obj_align(t.unit, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  return &t;
}

lv_obj_t* addPage(const char* name) {
  lv_obj_t* p = lv_tabview_add_tab(tv, name);
  lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(p, 0, 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_TRANSP, 0);
  return p;
}

// ---- compass drawing (north-up rose, heading arrow, true wind + COG markers) ----
static inline lv_point_t pol(lv_coord_t cx, lv_coord_t cy, float bearingDeg, float r) {
  float a = bearingDeg * (float)M_PI / 180.0f;
  return {(lv_coord_t)lroundf(cx + r * sinf(a)), (lv_coord_t)lroundf(cy - r * cosf(a))};
}

static void drawTriangle(lv_draw_ctx_t* ctx, lv_coord_t cx, lv_coord_t cy, float b,
                         float rTip, float rBase, float halfDeg, lv_color_t c) {
  lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
  d.bg_color = c; d.bg_opa = LV_OPA_COVER;
  lv_point_t pts[3] = {pol(cx, cy, b, rTip), pol(cx, cy, b - halfDeg, rBase), pol(cx, cy, b + halfDeg, rBase)};
  lv_draw_polygon(ctx, &d, pts, 3);
}

bool usingCog = false;
double headingDeg(bool& isTrue) {   // heading if available, otherwise COG (true)
  usingCog = false;
  if (hdgT.ok()) { isTrue = true;  return hdgT.v * 180.0 / M_PI; }
  if (hdgM.ok()) { isTrue = false; return hdgM.v * 180.0 / M_PI; }
  if (cogT.ok()) { isTrue = true; usingCog = true; return cogT.v * 180.0 / M_PI; }
  isTrue = false; return NAN;
}

static void compassDraw(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_target(e);
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  lv_area_t a; lv_obj_get_coords(obj, &a);
  lv_coord_t cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
  float R = lv_area_get_width(&a) / 2.0f - 2;

  // outer ring
  lv_draw_arc_dsc_t arc; lv_draw_arc_dsc_init(&arc);
  arc.color = lv_color_hex(th->ring); arc.width = 3;
  lv_point_t c = {cx, cy};
  lv_draw_arc(ctx, &arc, &c, (uint16_t)R, 0, 360);

  // ticks + labels
  lv_draw_line_dsc_t ln; lv_draw_line_dsc_init(&ln);
  lv_draw_label_dsc_t lb; lv_draw_label_dsc_init(&lb);
  lb.align = LV_TEXT_ALIGN_CENTER;
  for (int b = 0; b < 360; b += 10) {
    bool major = (b % 30) == 0;
    ln.color = lv_color_hex(major ? th->value : th->tick);
    ln.width = major ? 4 : 2;
    lv_point_t p1 = pol(cx, cy, b, R - 3), p2 = pol(cx, cy, b, R - (major ? 26 : 14));
    lv_draw_line(ctx, &ln, &p1, &p2);
    if (major) {
      char txt[4];
      const char* card = b == 0 ? "N" : b == 90 ? "E" : b == 180 ? "S" : b == 270 ? "W" : nullptr;
      if (card) strcpy(txt, card); else snprintf(txt, sizeof txt, "%d", b);
      lb.font = card ? &lv_font_montserrat_28 : &lv_font_montserrat_22;
      lb.color = (b == 0) ? RED : lv_color_hex(th->value);
      lv_point_t q = pol(cx, cy, b, R - 50);
      lv_coord_t lh = lv_font_get_line_height(lb.font);
      lv_area_t la = {(lv_coord_t)(q.x - 30), (lv_coord_t)(q.y - lh / 2), (lv_coord_t)(q.x + 30), (lv_coord_t)(q.y + lh / 2)};
      lv_draw_label(ctx, &lb, &la, txt, NULL);
    }
  }

  bool isTrue; double hdg = headingDeg(isTrue);

  // COG marker (amber) and true wind direction marker (green), on the tick band
  if (cogT.ok()) drawTriangle(ctx, cx, cy, cogT.v * 180 / M_PI, R - 30, R - 6, 4, AMBER);
  if (!isnan(hdg) && twa.ok()) drawTriangle(ctx, cx, cy, hdg + twa.v * 180 / M_PI, R - 34, R - 2, 6, GREEN);

  // heading arrow (red) between labels and centre readout
  if (!isnan(hdg)) {
    drawTriangle(ctx, cx, cy, hdg, R - 70, R - 108, 9, RED);
    ln.color = RED; ln.width = 10;
    lv_point_t s1 = pol(cx, cy, hdg, R - 106), s2 = pol(cx, cy, hdg, R - 128);
    lv_draw_line(ctx, &ln, &s1, &s2);
  }
}

void onCompassTap(lv_event_t*) { mode = (Mode)((mode + 1) % 3); }

// ======================= SETUP TAB (WiFi + Signal K settings) =======================
lv_obj_t *setupPanel, *taSsid, *taPass, *taHost, *taPort, *kb, *scanDd, *statusLbl;
lv_obj_t* setupLabels[6]; int nSetupLabels = 0;
int setupTabIndex = 0;

void loadSettings() {
  prefs.begin("skdisp", true);
  strlcpy(cfgSsid, prefs.getString("ssid", DEFAULT_SSID).c_str(), sizeof cfgSsid);
  strlcpy(cfgPass, prefs.getString("pass", DEFAULT_PASS).c_str(), sizeof cfgPass);
  strlcpy(cfgHost, prefs.getString("host", DEFAULT_HOST).c_str(), sizeof cfgHost);
  cfgPort = prefs.getUShort("port", DEFAULT_PORT);
  prefs.end();
}

void saveSettings() {
  prefs.begin("skdisp", false);
  prefs.putString("ssid", cfgSsid);
  prefs.putString("pass", cfgPass);
  prefs.putString("host", cfgHost);
  prefs.putUShort("port", cfgPort);
  prefs.end();
}

void connectAll() {
  Serial.printf("Connecting to WiFi '%s', Signal K %s:%u\n", cfgSsid, cfgHost, cfgPort);
  ws.disconnect();
  WiFi.disconnect();
  if (cfgSsid[0]) WiFi.begin(cfgSsid, cfgPass);
  ws.begin(cfgHost, cfgPort, "/signalk/v1/stream?subscribe=none");
}

void hideKeyboard() {
  lv_keyboard_set_textarea(kb, NULL);
  lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

void onTaFocus(lv_event_t* e) {
  lv_obj_t* ta = lv_event_get_target(e);
  lv_keyboard_set_textarea(kb, ta);
  lv_keyboard_set_mode(kb, ta == taPort ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
  lv_obj_clear_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

void onKbDone(lv_event_t*) { hideKeyboard(); }

void onSave(lv_event_t*) {
  hideKeyboard();
  strlcpy(cfgSsid, lv_textarea_get_text(taSsid), sizeof cfgSsid);
  strlcpy(cfgPass, lv_textarea_get_text(taPass), sizeof cfgPass);
  strlcpy(cfgHost, lv_textarea_get_text(taHost), sizeof cfgHost);
  int port = atoi(lv_textarea_get_text(taPort));
  cfgPort = (port > 0 && port < 65536) ? port : 3000;
  saveSettings();
  connectAll();
  lv_label_set_text(statusLbl, "Saved. Connecting...");
}

void onScan(lv_event_t*) {
  hideKeyboard();
  lv_label_set_text(statusLbl, "Scanning...");
  lv_refr_now(NULL);
  int n = WiFi.scanNetworks();          // blocks ~2-3 s
  String opts = "";
  for (int i = 0; i < n && i < 15; i++) {
    String name = WiFi.SSID(i);
    if (name.length() == 0 || opts.indexOf(name + "\n") >= 0) continue;
    opts += name + "\n";
  }
  WiFi.scanDelete();
  if (opts.length()) {
    opts.remove(opts.length() - 1);
    lv_dropdown_set_options(scanDd, opts.c_str());
    lv_obj_clear_flag(scanDd, LV_OBJ_FLAG_HIDDEN);
    lv_dropdown_open(scanDd);
    lv_label_set_text(statusLbl, "Pick a network");
  } else lv_label_set_text(statusLbl, "No networks found");
}

void onScanPick(lv_event_t*) {
  char buf[33];
  lv_dropdown_get_selected_str(scanDd, buf, sizeof buf);
  lv_textarea_set_text(taSsid, buf);
  lv_obj_add_flag(scanDd, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t* setupRow(lv_obj_t* parent, int y, const char* label, const char* value, int w) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, label);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
  lv_obj_set_pos(l, 4, y + 10);
  setupLabels[nSetupLabels++] = l;
  lv_obj_t* ta = lv_textarea_create(parent);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_text(ta, value);
  lv_obj_set_style_text_font(ta, &lv_font_montserrat_20, 0);
  lv_obj_set_size(ta, w, 46);
  lv_obj_set_pos(ta, 150, y);
  lv_obj_add_event_cb(ta, onTaFocus, LV_EVENT_FOCUSED, NULL);
  lv_obj_add_event_cb(ta, onTaFocus, LV_EVENT_CLICKED, NULL);
  return ta;
}

lv_obj_t* setupButton(lv_obj_t* parent, const char* text, int x, int y, int w, lv_event_cb_t cb) {
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, w, 50);
  lv_obj_set_pos(b, x, y);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  return b;
}

void buildSetupTab() {
  lv_obj_t* pg = addPage("Setup");
  setupTabIndex = lv_obj_get_child_cnt(lv_tabview_get_content(tv)) - 1;
  setupPanel = lv_obj_create(pg);
  lv_obj_set_pos(setupPanel, 6, 6);
  lv_obj_set_size(setupPanel, 788, 398);
  lv_obj_clear_flag(setupPanel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_border_width(setupPanel, 0, 0);
  lv_obj_set_style_radius(setupPanel, 8, 0);

  char portStr[8]; snprintf(portStr, sizeof portStr, "%u", cfgPort);
  taSsid = setupRow(setupPanel, 0,   "WiFi name", cfgSsid, 380);
  taPass = setupRow(setupPanel, 54,  "Password",  cfgPass, 380);
  taHost = setupRow(setupPanel, 108, "SK host",   cfgHost, 380);
  taPort = setupRow(setupPanel, 162, "SK port",   portStr, 160);
  lv_textarea_set_password_mode(taPass, true);
  lv_textarea_set_accepted_chars(taPort, "0123456789");
  lv_textarea_set_max_length(taPort, 5);

  setupButton(setupPanel, "Scan", 545, 0, 120, onScan);
  setupButton(setupPanel, "Save & connect", 545, 158, 220, onSave);

  scanDd = lv_dropdown_create(setupPanel);
  lv_obj_set_pos(scanDd, 545, 56);
  lv_obj_set_width(scanDd, 220);
  lv_obj_set_style_text_font(scanDd, &lv_font_montserrat_20, 0);
  lv_obj_add_flag(scanDd, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(scanDd, onScanPick, LV_EVENT_VALUE_CHANGED, NULL);

  statusLbl = lv_label_create(setupPanel);
  lv_obj_set_style_text_font(statusLbl, &lv_font_montserrat_20, 0);
  lv_obj_set_pos(statusLbl, 4, 230);
  lv_obj_set_width(statusLbl, 760);
  lv_label_set_text(statusLbl, "");
  setupLabels[nSetupLabels++] = statusLbl;

  // keyboard floats above everything, hidden until a field is tapped
  kb = lv_keyboard_create(lv_layer_top());
  lv_obj_set_size(kb, 800, 220);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_text_font(kb, &lv_font_montserrat_20, 0);
  lv_obj_add_event_cb(kb, onKbDone, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(kb, onKbDone, LV_EVENT_CANCEL, NULL);
  lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

void buildUi() {
  tv = lv_tabview_create(lv_scr_act(), LV_DIR_BOTTOM, 70);
  lv_obj_t* btns = lv_tabview_get_tab_btns(tv);
  lv_obj_set_style_text_font(btns, &lv_font_montserrat_28, 0);

  // ---- Boat: 4 corner tiles + compass ----
  lv_obj_t* p = addPage("Boat");
  tBsp = addTile(p,   6,   6, 188, 197, "BOAT SPD", "kn", FONT_BIG);
  tTws = addTile(p,   6, 207, 188, 197, "TWS",      "kn", FONT_BIG);
  tTwa = addTile(p, 606,   6, 188, 197, "TWA",      "",   FONT_BIG);
  tDep = addTile(p, 606, 207, 188, 197, "DEPTH",    "ft", FONT_BIG);

  compass = lv_obj_create(p);
  lv_obj_set_size(compass, 396, 396);
  lv_obj_set_pos(compass, 202, 7);
  lv_obj_set_style_radius(compass, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(compass, 0, 0);
  lv_obj_clear_flag(compass, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(compass, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(compass, compassDraw, LV_EVENT_DRAW_MAIN_END, NULL);
  lv_obj_add_event_cb(compass, onCompassTap, LV_EVENT_CLICKED, NULL);

  hdgLbl = lv_label_create(compass);
  lv_obj_set_style_text_font(hdgLbl, FONT_BIG, 0);
  lv_label_set_text(hdgLbl, "--");
  lv_obj_align(hdgLbl, LV_ALIGN_CENTER, 0, -6);
  hdgSub = lv_label_create(compass);
  lv_obj_set_style_text_font(hdgSub, &lv_font_montserrat_22, 0);
  lv_label_set_text(hdgSub, "HDG");
  lv_obj_align(hdgSub, LV_ALIGN_CENTER, 0, 52);

  // ---- 2x2 pages ----
  auto grid = [&](const char* name, const char* t[4], const char* u[4], Tile** out[4]) {
    lv_obj_t* pg = addPage(name);
    for (int i = 0; i < 4; i++)
      *out[i] = addTile(pg, 6 + (i % 2) * 399, 6 + (i / 2) * 201, 389, 197, t[i], u[i], FONT_HUGE);
  };
  // Electrical: 3 columns (House | Solar | OpenPlotter) x 2 rows (volts, amps)
  {
    lv_obj_t* pg = addPage("Electrical");
    const char* t[] = {"HOUSE V", "SOLAR V", "PI V", "HOUSE A", "SOLAR A", "PI A"};
    const char* u[] = {"V", "V", "V", "A", "A", "A"};
    Tile** o[] = {&tHV, &tSolV, &tPiV, &tHA, &tSolA, &tPiA};
    for (int i = 0; i < 6; i++)
      *o[i] = addTile(pg, 6 + (i % 3) * 264, 6 + (i / 3) * 201, 260, 197, t[i], u[i], FONT_HUGE);
  }
  const char* gT[] = {"RPM", "COOLANT", "OIL PRESS", "HOURS"};      const char* gU[] = {"", "F", "psi", "h"};
  Tile** gO[] = {&tRpm, &tCool, &tOil, &tHrs};  grid("Engine", gT, gU, gO);
  const char* mT[] = {"AIR", "HUMIDITY", "PRESSURE", "WATER"};      const char* mU[] = {"F", "%", "mbar", "F"};
  Tile** mO[] = {&tAir, &tHum, &tPres, &tWat};  grid("Temperature", mT, mU, mO);

  buildSetupTab();
}

void applyTheme() {
  lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(th->screen), 0);
  lv_obj_set_style_bg_color(tv, lv_color_hex(th->screen), 0);
  lv_obj_set_style_bg_color(lv_tabview_get_content(tv), lv_color_hex(th->screen), 0);
  for (int i = 0; i < nTiles; i++) {
    lv_obj_set_style_bg_color(tiles[i].box, lv_color_hex(th->tile), 0);
    lv_obj_set_style_text_color(tiles[i].title, lv_color_hex(th->title), 0);
    lv_obj_set_style_text_color(tiles[i].val, lv_color_hex(th->value), 0);
    lv_obj_set_style_text_color(tiles[i].unit, lv_color_hex(th->unit), 0);
  }
  lv_obj_set_style_bg_color(compass, lv_color_hex(th->tile), 0);
  lv_obj_set_style_bg_color(setupPanel, lv_color_hex(th->tile), 0);
  for (int i = 0; i < nSetupLabels; i++) lv_obj_set_style_text_color(setupLabels[i], lv_color_hex(th->value), 0);
  lv_obj_set_style_text_color(hdgLbl, lv_color_hex(th->value), 0);
  lv_obj_set_style_text_color(hdgSub, lv_color_hex(th->title), 0);

  lv_obj_t* btns = lv_tabview_get_tab_btns(tv);
  lv_obj_set_style_bg_color(btns, lv_color_hex(th->tabBar), 0);
  lv_obj_set_style_text_color(btns, lv_color_hex(th->title), LV_PART_ITEMS);
  lv_obj_set_style_text_color(btns, lv_color_hex(th->value), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(btns, lv_color_hex(th->tabOn), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_opa(btns, LV_OPA_COVER, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_invalidate(compass);
}

// ---- formatting ----
void setVal(Tile* t, const Val& v, double scale, double ofs, const char* fmt) {
  if (!v.ok()) { lv_label_set_text(t->val, "--"); return; }
  lv_label_set_text_fmt(t->val, fmt, v.v * scale + ofs);
}

const double KN = 1.943844, DEG = 57.2957795;
const double K2F_S = 1.8, K2F_O = -459.67;

void refreshUi(lv_timer_t*) {
  // theme (cheap check, only restyles on change)
  const Theme* want = isNightNow() ? &DARK : &LIGHT;
  if (want != th) { th = want; applyTheme(); }

  // Boat
  setVal(tBsp, stw.ok() ? stw : sog, KN, 0, "%.1f");
  lv_label_set_text(tBsp->title, stw.ok() ? "BOAT SPD" : "SOG");
  setVal(tTws, tws, KN, 0, "%.1f");
  setVal(tDep, depth, 3.28084, 0, "%.1f");

  if (twa.ok()) {
    double a = twa.v * DEG;                                    // -180..180, negative = port
    lv_label_set_text_fmt(tTwa->val, "%.0f\xC2\xB0", fabs(a));
    lv_label_set_text(tTwa->unit, a < 0 ? "PORT" : "STBD");
    lv_obj_set_style_text_color(tTwa->val, a < 0 ? RED : GREEN, 0);
  } else {
    lv_label_set_text(tTwa->val, "--"); lv_label_set_text(tTwa->unit, "");
    lv_obj_set_style_text_color(tTwa->val, lv_color_hex(th->value), 0);
  }

  bool isTrue; double hdg = headingDeg(isTrue);
  if (!isnan(hdg)) {
    lv_label_set_text_fmt(hdgLbl, "%03.0f\xC2\xB0", fmod(hdg + 360.0, 360.0));
    lv_label_set_text(hdgSub, usingCog ? "COG  T" : (isTrue ? "HDG  T" : "HDG  M"));
  } else { lv_label_set_text(hdgLbl, "--"); lv_label_set_text(hdgSub, "HDG"); }
  lv_obj_invalidate(compass);   // redraw arrow/markers at 2 Hz

  // Electrical
  setVal(tHV,   houseV, 1, 0, "%.2f");
  setVal(tHA,   houseA, 1, 0, "%.2f");
  setVal(tSolV, solarV, 1, 0, "%.2f");
  setVal(tSolA, solarA, 1, 0, "%.2f");
  setVal(tPiV,  piV,    1, 0, "%.2f");
  setVal(tPiA,  piA,    1, 0, "%.2f");

  // Engine (revolutions are Hz in Signal K)
  setVal(tRpm, rpmHz, 60, 0, "%.0f");
  setVal(tCool, coolantK, K2F_S, K2F_O, "%.0f\xC2\xB0");
  setVal(tOil, oilPa, 1.0 / 6894.76, 0, "%.0f");
  setVal(tHrs, runS, 1.0 / 3600, 0, "%.0f");

  // Temperature
  setVal(tAir,  airK,       K2F_S, K2F_O, "%.1f\xC2\xB0");
  setVal(tHum,  humidity,   100,   0,     "%.0f");
  setVal(tPres, pressurePa, 0.01,  0,     "%.1f");
  setVal(tWat,  waterK,     K2F_S, K2F_O, "%.0f\xC2\xB0");

  // Setup tab status line (only while it's showing)
  static uint32_t lastStatus = 0;
  if (lv_tabview_get_tab_act(tv) == setupTabIndex && millis() - lastStatus > 1000) {
    lastStatus = millis();
    if (WiFi.isConnected())
      lv_label_set_text_fmt(statusLbl, "WiFi: connected  %s  (%d dBm)\nSignal K: %s",
                            WiFi.localIP().toString().c_str(), WiFi.RSSI(),
                            skConnected ? "connected" : "not connected - check host / port");
    else
      lv_label_set_text_fmt(statusLbl, "WiFi: not connected to '%s'\nSignal K: waiting for WiFi", cfgSsid);
  }
}

// ======================= BOARD DRIVERS (Waveshare ESP32-S3-Touch-LCD-4.3) =======================
#define I2C_SDA 8
#define I2C_SCL 9
#define TOUCH_INT 4
#define LCD_W 800
#define LCD_H 480

// CH422G IO expander: EXIO1 = touch reset, EXIO2 = backlight, EXIO3 = LCD reset, EXIO5 = USB/CAN select
#define CH422G_MODE 0x24
#define CH422G_OUT  0x38
uint8_t exioState = 0;
void exioWrite(uint8_t bit, bool on) {
  if (on) exioState |= (1 << bit); else exioState &= ~(1 << bit);
  Wire.beginTransmission(CH422G_OUT); Wire.write(exioState); Wire.endTransmission();
}

// GT911 touch
uint8_t gtAddr = 0x5D;
bool gtRead(uint16_t reg, uint8_t* buf, uint8_t n) {
  Wire.beginTransmission(gtAddr); Wire.write(reg >> 8); Wire.write(reg & 0xFF);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(gtAddr, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}
void gtWrite(uint16_t reg, uint8_t v) {
  Wire.beginTransmission(gtAddr); Wire.write(reg >> 8); Wire.write(reg & 0xFF); Wire.write(v);
  Wire.endTransmission();
}

esp_lcd_panel_handle_t panel = NULL;

void boardInit() {
  Wire.begin(I2C_SDA, I2C_SCL, 400000);

  // expander: enable outputs, hold LCD + touch in reset, backlight off
  Wire.beginTransmission(CH422G_MODE); Wire.write(0x01); Wire.endTransmission();
  exioState = 0; exioWrite(1, false);
  pinMode(TOUCH_INT, OUTPUT); digitalWrite(TOUCH_INT, LOW);   // INT low during reset -> GT911 addr 0x5D
  delay(20);
  exioWrite(3, true);   // LCD out of reset
  exioWrite(1, true);   // touch out of reset
  delay(60);
  pinMode(TOUCH_INT, INPUT);
  delay(50);
  uint8_t id[4];
  if (!gtRead(0x8140, id, 4)) { gtAddr = 0x14; }             // fall back to alternate address
  Serial.printf("GT911 at 0x%02X\n", gtAddr);
  Serial.printf("PSRAM: %s, %u bytes free\n", psramFound() ? "found" : "NOT FOUND", (unsigned)ESP.getFreePsram());

  // RGB panel
  esp_lcd_rgb_panel_config_t cfg = {};
  cfg.clk_src = LCD_CLK_SRC_DEFAULT;
  cfg.timings.pclk_hz = PCLK_HZ;
  cfg.timings.h_res = LCD_W;
  cfg.timings.v_res = LCD_H;
  cfg.timings.hsync_pulse_width = 4;
  cfg.timings.hsync_back_porch = 8;
  cfg.timings.hsync_front_porch = 8;
  cfg.timings.vsync_pulse_width = 4;
  cfg.timings.vsync_back_porch = 8;
  cfg.timings.vsync_front_porch = 8;
  cfg.timings.flags.pclk_active_neg = 1;
  cfg.data_width = 16;
  cfg.num_fbs = 1;
#if USE_BOUNCE_BUFFER
  cfg.bounce_buffer_size_px = LCD_W * 10;   // CPU copies PSRAM -> SRAM in an interrupt
#else
  cfg.bounce_buffer_size_px = 0;            // DMA reads the frame buffer straight from PSRAM
#endif
  cfg.hsync_gpio_num = 46;
  cfg.vsync_gpio_num = 3;
  cfg.de_gpio_num = 5;
  cfg.pclk_gpio_num = 7;
  cfg.disp_gpio_num = -1;
  const int data[16] = {14, 38, 18, 17, 10,        // B3..B7
                        39, 0, 45, 48, 47, 21,     // G2..G7
                        1, 2, 42, 41, 40};         // R3..R7
  for (int i = 0; i < 16; i++) cfg.data_gpio_nums[i] = data[i];
  cfg.flags.fb_in_psram = 1;
  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&cfg, &panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(panel));

  exioWrite(2, true);   // backlight on
  Serial.println("Panel started, backlight on");

#if DISPLAY_TEST
  // Color bars straight to the panel (no LVGL): red, green, blue, white, black
  static uint16_t line[LCD_W];
  const uint16_t colors[] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000};
  for (int band = 0; band < 5; band++) {
    for (int x = 0; x < LCD_W; x++) line[x] = colors[band];
    for (int y = band * (LCD_H / 5); y < (band + 1) * (LCD_H / 5); y++)
      esp_lcd_panel_draw_bitmap(panel, 0, y, LCD_W, y + 1, line);
  }
  Serial.println("Test pattern drawn: red / green / blue / white / black bands");
  delay(2000);
#endif
}

// ---- LVGL glue ----
static lv_disp_draw_buf_t drawBuf;
static lv_disp_drv_t dispDrv;
static lv_indev_drv_t indevDrv;

void flushCb(lv_disp_drv_t* drv, const lv_area_t* a, lv_color_t* px) {
  esp_lcd_panel_draw_bitmap(panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px);
  lv_disp_flush_ready(drv);
}

void touchCb(lv_indev_drv_t*, lv_indev_data_t* data) {
  static int16_t lx = 0, ly = 0;
  uint8_t st;
  data->state = LV_INDEV_STATE_REL;
  if (gtRead(0x814E, &st, 1) && (st & 0x80)) {
    if ((st & 0x0F) > 0) {
      uint8_t p[4];
      if (gtRead(0x8150, p, 4)) {
        lx = p[0] | (p[1] << 8); ly = p[2] | (p[3] << 8);
        data->state = LV_INDEV_STATE_PR;
      }
    }
    gtWrite(0x814E, 0);   // clear status
  }
  data->point.x = lx; data->point.y = ly;
}

void lvglInit() {
  lv_init();
  const size_t n = LCD_W * 30;   // 30-line partial buffers in internal RAM
  lv_color_t* b1 = (lv_color_t*)heap_caps_malloc(n * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  lv_color_t* b2 = (lv_color_t*)heap_caps_malloc(n * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  if (!b1) { Serial.println("ERROR: no RAM for LVGL draw buffer"); while (1) delay(1000); }
  if (!b2) { Serial.println("single draw buffer"); }
  lv_disp_draw_buf_init(&drawBuf, b1, b2, n);
  lv_disp_drv_init(&dispDrv);
  dispDrv.hor_res = LCD_W; dispDrv.ver_res = LCD_H;
  dispDrv.flush_cb = flushCb; dispDrv.draw_buf = &drawBuf;
  lv_disp_drv_register(&dispDrv);
  lv_indev_drv_init(&indevDrv);
  indevDrv.type = LV_INDEV_TYPE_POINTER; indevDrv.read_cb = touchCb;
  lv_indev_drv_register(&indevDrv);
}

// ======================= SETUP / LOOP =======================
void setup() {
  Serial.begin(115200);
  delay(1500);     // time to open the Serial Monitor
  Serial.println("Signal K display starting");

  loadSettings();
  boardInit();
  lvglInit();      Serial.println("LVGL started");
  buildUi();       Serial.println("UI built");
  applyTheme();
  lv_timer_create(refreshUi, UPDATE_MS, NULL);   // 2 Hz

  Serial.println("Starting WiFi");
  WiFi.persistent(false);        // don't write WiFi settings to flash on every boot
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);          // lower latency, steadier picture
  WiFi.setAutoReconnect(true);
  ws.onEvent(wsEvent);
  ws.setReconnectInterval(3000);
  connectAll();
  if (!cfgSsid[0]) lv_tabview_set_act(tv, setupTabIndex, LV_ANIM_OFF);   // first run: open Setup
  Serial.println("Setup done");
}

void loop() {
  static uint32_t lastLog = 0;
  if (millis() - lastLog > 5000) {
    lastLog = millis();
    Serial.printf("WiFi %s  IP %s  RSSI %d\n", WiFi.isConnected() ? "up" : "down",
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
  }
  ws.loop();
  lv_timer_handler();
  delay(2);
}
