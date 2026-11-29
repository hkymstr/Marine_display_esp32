// NMEA 2000 compass display for Waveshare ESP32-S3-Touch-LCD-4.3B (800x480)
// Reads the backbone directly through the board's CAN port. No WiFi.
//
// Tabs: Boat | Electrical | Engine | Temperature | Settings
// Settings: screen update rate (1/2/4/10 Hz) and display mode (Auto/Day/Night),
//           saved to flash. Auto picks light/dark from sun elevation computed from
//           GPS position + time on the bus. Tap the compass to cycle the display mode.
//
// Libraries: NMEA2000 (ttlappalainen), LVGL 8.3/8.4 (from Waveshare's 4.3B package)
//            Preferences (built in to the ESP32 core)
//
// lv_conf.h: enable LV_FONT_MONTSERRAT_20, _22, _28; set LV_SPRINTF_CUSTOM 1.
//
// Big digit fonts (digits, space, - . / % and degree sign only). Generate with lv_font_conv:
//   lv_font_conv --font Montserrat-SemiBold.ttf -r 0x20-0x39,0xB0 --size 72  --bpp 4 --format lvgl -o font_big_72.c
//   lv_font_conv --font Montserrat-SemiBold.ttf -r 0x20-0x39,0xB0 --size 110 --bpp 4 --format lvgl -o font_huge_110.c
// Put both .c files in the sketch folder, or set USE_CUSTOM_FONTS 0 for Montserrat 48.

#include <Arduino.h>
#include <Preferences.h>
#include <NMEA2000.h>
#include <N2kMessages.h>
#include "driver/twai.h"
#include <lvgl.h>
#include "types.h"
#include <math.h>

#define USE_CUSTOM_FONTS 1
#if USE_CUSTOM_FONTS
LV_FONT_DECLARE(font_big_72);
LV_FONT_DECLARE(font_huge_110);
#define FONT_BIG  (&font_big_72)
#define FONT_HUGE (&font_huge_110)
#else
#define FONT_BIG  (&lv_font_montserrat_48)
#define FONT_HUGE (&lv_font_montserrat_48)
#endif

// ---- CAN pins: VERIFY against Waveshare's 4.3B TWAI example / schematic ----
// If CAN is muxed with USB through the CH422G expander, select CAN in setup().
#define CAN_TX_PIN GPIO_NUM_20
#define CAN_RX_PIN GPIO_NUM_19

// ---- instances on your bus (check them later on a bus monitor) ----
const uint8_t ENGINE_INST = 0;
const uint8_t HOUSE_BATT  = 0;
const uint8_t START_BATT  = 1;

// =====================================================================
// TWAI (ESP32-S3 CAN) driver for the NMEA2000 library
// =====================================================================
class tNMEA2000_twai : public tNMEA2000 {
 public:
  tNMEA2000_twai(gpio_num_t tx, gpio_num_t rx) : tNMEA2000(), txPin(tx), rxPin(rx) {}
  void checkBus() {
    twai_status_info_t s;
    if (twai_get_status_info(&s) != ESP_OK) return;
    if (s.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery();
    else if (s.state == TWAI_STATE_STOPPED) twai_start();
  }
 protected:
  bool CANOpen() override {
    twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(txPin, rxPin, TWAI_MODE_NORMAL);
    g.rx_queue_len = 64; g.tx_queue_len = 16;
    twai_timing_config_t t = TWAI_TIMING_CONFIG_250KBITS();
    twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    if (twai_driver_install(&g, &t, &f) != ESP_OK) return false;
    return twai_start() == ESP_OK;
  }
  bool CANSendFrame(unsigned long id, unsigned char len, const unsigned char* buf, bool wait_sent) override {
    twai_message_t m = {};
    m.extd = 1; m.identifier = id; m.data_length_code = len > 8 ? 8 : len;
    memcpy(m.data, buf, m.data_length_code);
    return twai_transmit(&m, wait_sent ? pdMS_TO_TICKS(10) : 0) == ESP_OK;
  }
  bool CANGetFrame(unsigned long& id, unsigned char& len, unsigned char* buf) override {
    twai_message_t m;
    while (twai_receive(&m, 0) == ESP_OK) {
      if (!m.extd || m.rtr) continue;
      id = m.identifier; len = m.data_length_code; memcpy(buf, m.data, len);
      return true;
    }
    return false;
  }
 private:
  gpio_num_t txPin, rxPin;
};

tNMEA2000_twai NMEA2000(CAN_TX_PIN, CAN_RX_PIN);

// =====================================================================
// Boat data (SI units)
// =====================================================================
// struct Val is defined in types.h
inline void set(Val& x, double v) { if (!N2kIsNA(v)) { x.v = v; x.t = millis(); } }

Val hdgT, hdgM, var, stw, sog, cog, aws, awa, twsS, twaS, depth, lat, lon;
Val houseV, houseA, houseSoc, startV;
Val rpm, coolant, oilP, hours;
Val waterT, airT, engRoomT, fridgeT;

double unixAtRx = NAN; uint32_t unixRxMs = 0;   // bus time (PGN 126992 / 129029)
volatile uint32_t msgCount = 0;

static inline double wrapPi(double a) { while (a > M_PI) a -= 2 * M_PI; while (a < -M_PI) a += 2 * M_PI; return a; }

void HandleN2k(const tN2kMsg& m) {
  msgCount++;
  unsigned char sid, inst; double a, b;

  switch (m.PGN) {
    case 127250: {  // heading
      tN2kHeadingReference ref; double dev, v;
      if (ParseN2kHeading(m, sid, a, dev, v, ref)) {
        if (ref == N2khr_true) set(hdgT, a); else set(hdgM, a);
        set(var, v);
      }
    } break;
    case 127258: {  // magnetic variation
      tN2kMagneticVariation src; uint16_t days;
      if (ParseN2kMagneticVariation(m, sid, src, days, a)) set(var, a);
    } break;
    case 128259: {  // speed through water
      tN2kSpeedWaterReferenceType swrt;
      if (ParseN2kBoatSpeed(m, sid, a, b, swrt)) set(stw, a);
    } break;
    case 129026: {  // COG/SOG
      tN2kHeadingReference ref;
      if (ParseN2kCOGSOGRapid(m, sid, ref, a, b)) { if (ref == N2khr_true) set(cog, a); set(sog, b); }
    } break;
    case 129025:
      if (ParseN2kPositionRapid(m, a, b)) { set(lat, a); set(lon, b); }
      break;
    case 128267:    // depth (+offset if configured on the transducer)
      if (ParseN2kWaterDepth(m, sid, a, b)) { if (!N2kIsNA(a) && !N2kIsNA(b)) a += b; set(depth, a); }
      break;
    case 130306: {  // wind
      tN2kWindReference ref;
      if (ParseN2kWindSpeed(m, sid, a, b, ref)) {
        if (ref == N2kWind_Apparent) { set(aws, a); set(awa, b); }
        else if (ref == N2kWind_True_water) { set(twsS, a); set(twaS, b); }
      }
    } break;
    case 126992: {  // system time
      uint16_t days; tN2kTimeSource src;
      if (ParseN2kSystemTime(m, sid, days, a, src) && !N2kIsNA(a) && days != N2kUInt16NA) {
        unixAtRx = days * 86400.0 + a; unixRxMs = millis();
      }
    } break;
    case 127488: {  // engine rapid
      int8_t trim;
      if (ParseN2kEngineParamRapid(m, inst, a, b, trim) && inst == ENGINE_INST) set(rpm, a);
    } break;
    case 127489: {  // engine dynamic
      double oilT, alt, fuel, hrs, coolP, fuelP; int8_t load, torque;
      tN2kEngineDiscreteStatus1 s1; tN2kEngineDiscreteStatus2 s2;
      if (ParseN2kEngineDynamicParam(m, inst, a, oilT, b, alt, fuel, hrs, coolP, fuelP, load, torque, s1, s2)
          && inst == ENGINE_INST) { set(oilP, a); set(coolant, b); set(hours, hrs); }
    } break;
    case 127508: {  // battery status
      double cur, tmp;
      if (ParseN2kDCBatStatus(m, inst, a, cur, tmp, sid)) {
        if (inst == HOUSE_BATT) { set(houseV, a); set(houseA, cur); }
        else if (inst == START_BATT) set(startV, a);
      }
    } break;
    case 127506: {  // DC detailed status (state of charge)
      tN2kDCType type; unsigned char soc, soh; double rem, ripple, cap;
      if (ParseN2kDCStatus(m, sid, inst, type, soc, soh, rem, ripple, cap) && inst == HOUSE_BATT && soc != N2kUInt8NA)
        set(houseSoc, soc);
    } break;
    case 130310: {  // outside environment (water / air)
      double pres;
      if (ParseN2kOutsideEnvironmentalParameters(m, sid, a, b, pres)) { set(waterT, a); set(airT, b); }
    } break;
    case 130312:
    case 130316: {  // temperature, by source type
      tN2kTempSource src; double setT; bool ok;
      ok = (m.PGN == 130312) ? ParseN2kTemperature(m, sid, inst, src, a, setT)
                             : ParseN2kTemperatureExt(m, sid, inst, src, a, setT);
      if (!ok) break;
      switch ((int)src) {   // 0 sea, 1 outside, 3 engine room, 7 refrigeration
        case 0: set(waterT, a); break;
        case 1: set(airT, a); break;
        case 3: set(engRoomT, a); break;
        case 7: set(fridgeT, a); break;
      }
    } break;
  }
}

// ---- derived values ----
double headingDeg(bool& isTrue) {   // true if possible, else magnetic
  if (hdgT.ok()) { isTrue = true; return hdgT.v * 180 / M_PI; }
  if (hdgM.ok()) {
    isTrue = var.ok();
    return (hdgM.v + (isTrue ? var.v : 0)) * 180 / M_PI;
  }
  isTrue = false; return NAN;
}

bool trueWind(double& tws, double& twa) {   // twa -pi..pi, + = starboard
  if (twsS.ok() && twaS.ok()) { tws = twsS.v; twa = wrapPi(twaS.v); return true; }
  const Val& bsp = stw.ok() ? stw : sog;
  if (!aws.ok() || !awa.ok() || !bsp.ok()) return false;
  double A = wrapPi(awa.v);
  double x = aws.v * cos(A) - bsp.v, y = aws.v * sin(A);
  tws = hypot(x, y); twa = atan2(y, x);
  return true;
}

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

// =====================================================================
// Settings (saved in NVS)
// =====================================================================
Preferences prefs;
const uint16_t RATE_MS[] = {1000, 500, 250, 100};
const char* RATE_MAP[] = {"1 Hz", "2 Hz", "4 Hz", "10 Hz", ""};
const char* MODE_MAP[] = {"Auto", "Day", "Night", ""};
uint8_t rateIdx = 1;            // default 2 Hz
enum Mode : uint8_t { AUTO, DAY, NIGHT } mode = AUTO;

// =====================================================================
// Theme
// =====================================================================
struct Theme { uint32_t screen, tile, title, value, unit, ring, tick, tabBar, tabOn; };
const Theme DARK  = {0x000000, 0x101820, 0x8AA4B8, 0xFFFFFF, 0x8AA4B8, 0x5A6B78, 0x8AA4B8, 0x161C22, 0x1F2830};
const Theme LIGHT = {0xE6EBEF, 0xFFFFFF, 0x5A6B78, 0x0B1620, 0x5A6B78, 0x9AA8B3, 0x5A6B78, 0xD5DCE2, 0xFFFFFF};
const Theme* th = &DARK;

bool wantDark() {
  if (mode == DAY) return false;
  if (mode == NIGHT) return true;
  if (!isnan(unixAtRx) && millis() - unixRxMs < 3600000UL && lat.ok() && lon.ok()) {
    double now = unixAtRx + (millis() - unixRxMs) / 1000.0;
    double el = sunElevationDeg(lat.v, lon.v, now);
    if (th == &DARK) return el < 0;   // hysteresis: go light at sunrise...
    return el < -3;                   // ...go dark a little after sunset
  }
  return th == &DARK;                 // no time/position yet: keep current
}

// =====================================================================
// UI
// =====================================================================
const lv_color_t RED = lv_color_hex(0xFF3B30), GREEN = lv_color_hex(0x34C759), AMBER = lv_color_hex(0xF5A623);

lv_obj_t *tv, *compass, *hdgLbl, *hdgSub, *rateM, *modeM, *busLbl;
lv_obj_t* setupRows[3]; lv_obj_t* setupLbls[4];
lv_timer_t* refreshTimer;

// struct Tile is defined in types.h
Tile tiles[20]; int nTiles = 0;
Tile *tBsp, *tTws, *tTwa, *tDep;
Tile *tHV, *tHA, *tSoc, *tSV, *tRpm, *tCool, *tOil, *tHrs, *tWat, *tAir, *tEng, *tFrg;

Tile* addTile(lv_obj_t* page, int x, int y, int w, int h, const char* title, const char* unit, const lv_font_t* font) {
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

// ---- compass ----
static inline lv_point_t pol(lv_coord_t cx, lv_coord_t cy, float b, float r) {
  float a = b * (float)M_PI / 180.0f;
  return {(lv_coord_t)lroundf(cx + r * sinf(a)), (lv_coord_t)lroundf(cy - r * cosf(a))};
}
static void tri(lv_draw_ctx_t* ctx, lv_coord_t cx, lv_coord_t cy, float b, float rTip, float rBase, float half, lv_color_t c) {
  lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
  d.bg_color = c; d.bg_opa = LV_OPA_COVER;
  lv_point_t pts[3] = {pol(cx, cy, b, rTip), pol(cx, cy, b - half, rBase), pol(cx, cy, b + half, rBase)};
  lv_draw_polygon(ctx, &d, pts, 3);
}

static void compassDraw(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_target(e);
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  lv_area_t a; lv_obj_get_coords(obj, &a);
  lv_coord_t cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
  float R = lv_area_get_width(&a) / 2.0f - 2;

  lv_draw_arc_dsc_t arc; lv_draw_arc_dsc_init(&arc);
  arc.color = lv_color_hex(th->ring); arc.width = 3;
  lv_point_t c = {cx, cy};
  lv_draw_arc(ctx, &arc, &c, (uint16_t)R, 0, 360);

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
      lb.color = b == 0 ? RED : lv_color_hex(th->value);
      lv_point_t q = pol(cx, cy, b, R - 50);
      lv_coord_t lh = lv_font_get_line_height(lb.font);
      lv_area_t la = {(lv_coord_t)(q.x - 30), (lv_coord_t)(q.y - lh / 2), (lv_coord_t)(q.x + 30), (lv_coord_t)(q.y + lh / 2)};
      lv_draw_label(ctx, &lb, &la, txt, NULL);
    }
  }

  bool isTrue; double hdg = headingDeg(isTrue);
  double tws, twa;
  if (cog.ok()) tri(ctx, cx, cy, cog.v * 180 / M_PI, R - 30, R - 6, 4, AMBER);
  if (!isnan(hdg) && trueWind(tws, twa)) tri(ctx, cx, cy, hdg + twa * 180 / M_PI, R - 34, R - 2, 6, GREEN);
  if (!isnan(hdg)) {
    tri(ctx, cx, cy, hdg, R - 70, R - 108, 9, RED);
    ln.color = RED; ln.width = 10;
    lv_point_t s1 = pol(cx, cy, hdg, R - 106), s2 = pol(cx, cy, hdg, R - 128);
    lv_draw_line(ctx, &ln, &s1, &s2);
  }
}

// ---- settings handlers ----
void applyRate() { lv_timer_set_period(refreshTimer, RATE_MS[rateIdx]); }

void onRate(lv_event_t* e) {
  uint16_t id = lv_btnmatrix_get_selected_btn(lv_event_get_target(e));
  if (id >= 4) return;
  rateIdx = id; applyRate(); prefs.putUChar("rate", rateIdx);
}
void setMode(uint8_t m) {
  mode = (Mode)m; prefs.putUChar("mode", mode);
  lv_btnmatrix_set_btn_ctrl(modeM, mode, LV_BTNMATRIX_CTRL_CHECKED);
}
void onMode(lv_event_t* e) {
  uint16_t id = lv_btnmatrix_get_selected_btn(lv_event_get_target(e));
  if (id < 3) setMode(id);
}
void onCompassTap(lv_event_t*) { setMode((mode + 1) % 3); }

lv_obj_t* addSetting(lv_obj_t* page, int idx, const char* label, const char** map, int sel, lv_event_cb_t cb) {
  lv_obj_t* row = lv_obj_create(page);
  lv_obj_set_pos(row, 6, 6 + idx * 136); lv_obj_set_size(row, 788, 128);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_border_width(row, 0, 0); lv_obj_set_style_radius(row, 8, 0);
  setupRows[idx] = row;
  lv_obj_t* l = lv_label_create(row);
  lv_label_set_text(l, label);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_22, 0);
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
  setupLbls[idx] = l;
  lv_obj_t* m = lv_btnmatrix_create(row);
  lv_btnmatrix_set_map(m, map);
  lv_btnmatrix_set_btn_ctrl_all(m, LV_BTNMATRIX_CTRL_CHECKABLE);
  lv_btnmatrix_set_one_checked(m, true);
  lv_btnmatrix_set_btn_ctrl(m, sel, LV_BTNMATRIX_CTRL_CHECKED);
  lv_obj_set_size(m, 760, 72);
  lv_obj_align(m, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_text_font(m, &lv_font_montserrat_28, 0);
  lv_obj_add_event_cb(m, cb, LV_EVENT_VALUE_CHANGED, NULL);
  return m;
}

void buildUi() {
  tv = lv_tabview_create(lv_scr_act(), LV_DIR_BOTTOM, 70);
  lv_obj_set_style_text_font(lv_tabview_get_tab_btns(tv), &lv_font_montserrat_22, 0);

  // Boat
  lv_obj_t* p = addPage("Boat");
  tBsp = addTile(p,   6,   6, 188, 197, "BOAT SPD", "kn", FONT_BIG);
  tTws = addTile(p,   6, 207, 188, 197, "TWS",      "kn", FONT_BIG);
  tTwa = addTile(p, 606,   6, 188, 197, "TWA",      "",   FONT_BIG);
  tDep = addTile(p, 606, 207, 188, 197, "DEPTH",    "ft", FONT_BIG);
  compass = lv_obj_create(p);
  lv_obj_set_size(compass, 396, 396); lv_obj_set_pos(compass, 202, 7);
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

  // 2x2 pages
  auto grid = [&](const char* name, const char* t[4], const char* u[4], Tile** out[4]) {
    lv_obj_t* pg = addPage(name);
    for (int i = 0; i < 4; i++)
      *out[i] = addTile(pg, 6 + (i % 2) * 399, 6 + (i / 2) * 201, 389, 197, t[i], u[i], FONT_HUGE);
  };
  const char* eT[] = {"HOUSE V", "HOUSE A", "HOUSE SOC", "START V"}; const char* eU[] = {"V", "A", "", "V"};
  Tile** eO[] = {&tHV, &tHA, &tSoc, &tSV};      grid("Electrical", eT, eU, eO);
  const char* gT[] = {"RPM", "COOLANT", "OIL PRESS", "HOURS"};      const char* gU[] = {"", "F", "psi", "h"};
  Tile** gO[] = {&tRpm, &tCool, &tOil, &tHrs};  grid("Engine", gT, gU, gO);
  const char* mT[] = {"WATER", "AIR", "ENGINE RM", "FRIDGE"};       const char* mU[] = {"F", "F", "F", "F"};
  Tile** mO[] = {&tWat, &tAir, &tEng, &tFrg};   grid("Temperature", mT, mU, mO);

  // Settings
  p = addPage("Settings");
  rateM = addSetting(p, 0, "Update rate", RATE_MAP, rateIdx, onRate);
  modeM = addSetting(p, 1, "Display mode", MODE_MAP, mode, onMode);
  lv_obj_t* row = lv_obj_create(p);
  lv_obj_set_pos(row, 6, 278); lv_obj_set_size(row, 788, 126);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_border_width(row, 0, 0); lv_obj_set_style_radius(row, 8, 0);
  setupRows[2] = row;
  busLbl = lv_label_create(row);
  lv_obj_set_style_text_font(busLbl, &lv_font_montserrat_22, 0);
  lv_label_set_text(busLbl, "NMEA 2000: waiting...");
  lv_obj_align(busLbl, LV_ALIGN_LEFT_MID, 0, 0);
  setupLbls[2] = busLbl;
}

void applyTheme() {
  lv_color_t scr = lv_color_hex(th->screen), tile = lv_color_hex(th->tile);
  lv_obj_set_style_bg_color(lv_scr_act(), scr, 0);
  lv_obj_set_style_bg_color(tv, scr, 0);
  lv_obj_set_style_bg_color(lv_tabview_get_content(tv), scr, 0);
  for (int i = 0; i < nTiles; i++) {
    lv_obj_set_style_bg_color(tiles[i].box, tile, 0);
    lv_obj_set_style_text_color(tiles[i].title, lv_color_hex(th->title), 0);
    lv_obj_set_style_text_color(tiles[i].val, lv_color_hex(th->value), 0);
    lv_obj_set_style_text_color(tiles[i].unit, lv_color_hex(th->unit), 0);
  }
  for (int i = 0; i < 3; i++) {
    lv_obj_set_style_bg_color(setupRows[i], tile, 0);
    lv_obj_set_style_text_color(setupLbls[i], lv_color_hex(th->value), 0);
  }
  lv_obj_set_style_bg_color(compass, tile, 0);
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
const double KN = 1.943844, DEG = 57.2957795, K2F_S = 1.8, K2F_O = -459.67;

void refreshUi(lv_timer_t*) {
  const Theme* want = wantDark() ? &DARK : &LIGHT;
  if (want != th) { th = want; applyTheme(); }

  // Boat
  setVal(tBsp, stw.ok() ? stw : sog, KN, 0, "%.1f");
  lv_label_set_text(tBsp->title, stw.ok() ? "BOAT SPD" : "SOG");
  setVal(tDep, depth, 3.28084, 0, "%.1f");

  double tws, twa;
  if (trueWind(tws, twa)) {
    lv_label_set_text_fmt(tTws->val, "%.1f", tws * KN);
    double ad = twa * DEG;
    lv_label_set_text_fmt(tTwa->val, "%.0f\xC2\xB0", fabs(ad));
    lv_label_set_text(tTwa->unit, ad < 0 ? "PORT" : "STBD");
    lv_obj_set_style_text_color(tTwa->val, ad < 0 ? RED : GREEN, 0);
  } else {
    lv_label_set_text(tTws->val, "--"); lv_label_set_text(tTwa->val, "--"); lv_label_set_text(tTwa->unit, "");
    lv_obj_set_style_text_color(tTwa->val, lv_color_hex(th->value), 0);
  }

  bool isTrue; double hdg = headingDeg(isTrue);
  if (!isnan(hdg)) {
    lv_label_set_text_fmt(hdgLbl, "%03.0f\xC2\xB0", fmod(hdg + 720.0, 360.0));
    lv_label_set_text(hdgSub, isTrue ? "HDG  T" : "HDG  M");
  } else { lv_label_set_text(hdgLbl, "--"); lv_label_set_text(hdgSub, "HDG"); }
  lv_obj_invalidate(compass);

  // Electrical / Engine / Temperature
  setVal(tHV, houseV, 1, 0, "%.2f");
  setVal(tHA, houseA, 1, 0, "%.1f");
  setVal(tSoc, houseSoc, 1, 0, "%.0f%%");
  setVal(tSV, startV, 1, 0, "%.2f");
  setVal(tRpm, rpm, 1, 0, "%.0f");
  setVal(tCool, coolant, K2F_S, K2F_O, "%.0f\xC2\xB0");
  setVal(tOil, oilP, 1.0 / 6894.76, 0, "%.0f");
  setVal(tHrs, hours, 1.0 / 3600, 0, "%.0f");
  setVal(tWat, waterT, K2F_S, K2F_O, "%.0f\xC2\xB0");
  setVal(tAir, airT, K2F_S, K2F_O, "%.0f\xC2\xB0");
  setVal(tEng, engRoomT, K2F_S, K2F_O, "%.0f\xC2\xB0");
  setVal(tFrg, fridgeT, K2F_S, K2F_O, "%.0f\xC2\xB0");

  // bus status (once a second)
  static uint32_t lastBus = 0, lastCount = 0;
  if (millis() - lastBus >= 1000) {
    uint32_t c = msgCount;
    lv_label_set_text_fmt(busLbl, "NMEA 2000: %lu msg/s   Mode: %s%s",
                          (unsigned long)(c - lastCount), MODE_MAP[mode],
                          mode == AUTO ? (th == &DARK ? " (dark)" : " (light)") : "");
    lastCount = c; lastBus = millis();
  }
}

// =====================================================================
void setup() {
  Serial.begin(115200);
  prefs.begin("display", false);
  rateIdx = prefs.getUChar("rate", 1); if (rateIdx > 3) rateIdx = 1;
  mode = (Mode)prefs.getUChar("mode", AUTO); if (mode > NIGHT) mode = AUTO;

  // >>> Waveshare 4.3B display + touch + LVGL init goes here (from their demo) <<<
  //     Lessons from bring-up on the 4.3 (see docs/LESSONS_LEARNED.md):
  //     - Tools > PSRAM must be "OPI PSRAM" (QSPI/Disabled = black screen).
  //     - Set the RGB panel's bounce_buffer_size_px = 0. This sketch writes settings
  //       to flash (Preferences); a bounce buffer then crashes with
  //       "Cache disabled but cached memory region accessed".
  //     - Program and log through the UART USB-C port, USB CDC On Boot = Disabled.
  // >>> If CAN is muxed with USB, select CAN on the IO expander here <<<
  //     (EXIO5 high = CAN on GPIO19/20; the native USB port stops working, the UART port is unaffected)

  // If Waveshare's port runs LVGL in its own task, wrap these in its lock.
  buildUi();
  applyTheme();
  refreshTimer = lv_timer_create(refreshUi, RATE_MS[rateIdx], NULL);

  NMEA2000.SetN2kCANMsgBufSize(8);
  NMEA2000.SetMode(tNMEA2000::N2km_ListenOnly);   // passive: no address claim, never transmits
  NMEA2000.EnableForward(false);
  NMEA2000.SetMsgHandler(HandleN2k);
  if (!NMEA2000.Open()) Serial.println("CAN open failed - check pins");
}

void loop() {
  NMEA2000.ParseMessages();
  static uint32_t lastCheck = 0;
  if (millis() - lastCheck > 1000) { lastCheck = millis(); NMEA2000.checkBus(); }
  // If Waveshare's port does NOT run LVGL in its own task, uncomment:
  // lv_timer_handler();
  delay(1);
}
