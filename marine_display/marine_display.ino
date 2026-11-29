// Marine instrument display -- Waveshare ESP32-S3-Touch-LCD-4.3 / 4.3B (800x480)
//
// Data source (chosen on the Setup screen, saved to flash):
//   - WiFi  : Signal K server over WebSocket (server can be auto-found with mDNS)
//   - CAN   : NMEA 2000 straight off the backbone (listen-only)
//
// Pages (swipe left/right, wraps around): Boat | Electrical | Engine | Temperature
// Bottom bar: page name, page dots, gear button -> Setup screen (not part of the swipe loop)
// Theme: light by day, dark at night (sun elevation from GPS position + time).
//        Tap the compass to cycle Auto -> Day -> Night.
//
// Self-contained: drives the RGB panel (esp_lcd), GT911 touch and CH422G expander directly.
//
// Arduino IDE (see docs/PROGRAMMING.md):
//   esp32 by Espressif 3.0.x/3.1.x, Board "ESP32S3 Dev Module", USB CDC On Boot: Disabled,
//   PSRAM: OPI PSRAM, Flash 8MB (4.3) / 16MB (4.3B), Partition with a 3MB APP.
//   Program through the USB-C port labeled UART.
//   Libraries: lvgl 8.4.0, ArduinoJson 7.x, WebSockets (Markus Sattler), NMEA2000 (ttlappalainen)
//   Copy lv_conf.h to <sketchbook>\libraries\lv_conf.h

// ======================= BOARD =======================
#define BOARD_43B 0          // 0 = original ESP32-S3-Touch-LCD-4.3, 1 = 4.3B

#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <Wire.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <NMEA2000.h>
#include <N2kMessages.h>
#include "driver/twai.h"
#include <lvgl.h>
#include <math.h>
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"

#define USE_CUSTOM_FONTS 0   // 1 = use generated 72/110 pt digit fonts (tools/make_fonts.sh)
#if USE_CUSTOM_FONTS
LV_FONT_DECLARE(font_big_72);
LV_FONT_DECLARE(font_huge_110);
#define FONT_BIG  (&font_big_72)
#define FONT_HUGE (&font_huge_110)
#else
#define FONT_BIG  (&lv_font_montserrat_48)
#define FONT_HUGE (&lv_font_montserrat_48)
#endif

#define DISPLAY_TEST 0       // 1 = color bars for 2 s at startup (quick panel check)
#define USE_BOUNCE_BUFFER 0  // keep 0: a bounce buffer crashes on flash writes (settings, WiFi)
const uint32_t PCLK_HZ = 14 * 1000 * 1000;   // lower = fewer glitches while WiFi/flash is busy

// ======================= DEFAULTS / BOAT CONFIG =======================
const char* DEFAULT_HOST = "192.168.50.121";
const uint16_t DEFAULT_PORT = 3000;

// Battery channels: display names, Signal K paths, NMEA 2000 instances
const char* BATT_NAME[3] = {"HOUSE", "SOLAR", "PI"};
#define SK_BATT1 "electrical.batteries.House"
#define SK_BATT2 "electrical.batteries.Solar"
#define SK_BATT3 "electrical.batteries.Open_Plotter"
const uint8_t N2K_BATT_INST[3] = {0, 1, 2};

#define SK_ENGINE  "propulsion.port"   // N2K engine instance 0 usually shows up as "port"
#define SK_DEPTH   "environment.depth.belowTransducer"
const uint8_t N2K_ENGINE_INST = 0;

// CAN pins
#if BOARD_43B
#define CAN_TX_PIN GPIO_NUM_15
#define CAN_RX_PIN GPIO_NUM_16
#else
#define CAN_TX_PIN GPIO_NUM_20         // shared with native USB; EXIO5 high selects CAN
#define CAN_RX_PIN GPIO_NUM_19
#endif

// ======================= SHARED TYPES =======================
// Defined here, before the first function, so the Arduino IDE's auto-generated
// prototypes (inserted just above the first function) can see them.
struct Val {                     // a value from the bus/server, stale after 5 s
  double v = NAN; uint32_t t = 0;
  bool ok() const { return !isnan(v) && (millis() - t) < 5000; }
};
struct Tile { lv_obj_t *box, *title, *val, *unit; };   // one readout tile

// ======================= SETTINGS (saved in flash) =======================
enum Source : uint8_t { SRC_WIFI = 0, SRC_CAN = 1 };
enum Mode : uint8_t { AUTO = 0, DAY = 1, NIGHT = 2 };
const uint16_t RATE_MS[] = {1000, 500, 250, 100};

uint8_t cfgSource = SRC_WIFI;
char cfgSsid[33] = "", cfgPass[65] = "", cfgHost[64] = "";
uint16_t cfgPort = 3000;
uint8_t cfgRate = 1;          // index into RATE_MS (2 Hz)
Mode mode = AUTO;
Preferences prefs;

void loadSettings() {
  prefs.begin("mdisp", true);
  cfgSource = prefs.getUChar("src", SRC_WIFI);
  strlcpy(cfgSsid, prefs.getString("ssid", "").c_str(), sizeof cfgSsid);
  strlcpy(cfgPass, prefs.getString("pass", "").c_str(), sizeof cfgPass);
  strlcpy(cfgHost, prefs.getString("host", DEFAULT_HOST).c_str(), sizeof cfgHost);
  cfgPort = prefs.getUShort("port", DEFAULT_PORT);
  cfgRate = prefs.getUChar("rate", 1);
  mode = (Mode)prefs.getUChar("mode", AUTO);
  prefs.end();
  if (cfgSource > SRC_CAN) cfgSource = SRC_WIFI;
  if (cfgRate > 3) cfgRate = 1;
  if (mode > NIGHT) mode = AUTO;
}

void saveSettings() {
  prefs.begin("mdisp", false);
  prefs.putUChar("src", cfgSource);
  prefs.putString("ssid", cfgSsid);
  prefs.putString("pass", cfgPass);
  prefs.putString("host", cfgHost);
  prefs.putUShort("port", cfgPort);
  prefs.putUChar("rate", cfgRate);
  prefs.putUChar("mode", mode);
  prefs.end();
}

// ======================= DATA (SI units, same for both sources) =======================
inline void setV(Val& x, double v) { if (!isnan(v) && !N2kIsNA(v)) { x.v = v; x.t = millis(); } }

Val hdgT, hdgM, varM, stw, sog, cogT, aws, awa, twsS, twaS, depth;
Val bV[3], bA[3];
Val engHz, coolantK, oilPa, runS;
Val waterK, airK, humidity, pressurePa;      // humidity as ratio 0..1

double gpsUnix = NAN; uint32_t gpsT = 0;     // UTC seconds since 1970, and when received
double posLat = NAN, posLon = NAN; uint32_t posT = 0;
char sunState[12] = ""; uint32_t sunT = 0;   // Signal K environment.sun (derived-data plugin)
volatile uint32_t msgCount = 0;              // Signal K deltas or NMEA 2000 messages
bool skConnected = false;

static inline double wrapPi(double a) { while (a > M_PI) a -= 2 * M_PI; while (a < -M_PI) a += 2 * M_PI; return a; }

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
  double d = unixSec / 86400.0 - 10957.5;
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

// ---- derived values ----
bool usingCog = false;
double headingDeg(bool& isTrue) {   // true heading if possible, then magnetic, then COG
  usingCog = false;
  if (hdgT.ok()) { isTrue = true; return hdgT.v * 180 / M_PI; }
  if (hdgM.ok()) { isTrue = varM.ok(); return (hdgM.v + (isTrue ? varM.v : 0)) * 180 / M_PI; }
  if (cogT.ok()) { isTrue = true; usingCog = true; return cogT.v * 180 / M_PI; }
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

// ======================= SIGNAL K (WiFi) =======================
WebSocketsClient ws;

struct Sub { const char* path; Val* val; };
Sub subs[] = {
  {"navigation.headingTrue", &hdgT},
  {"navigation.headingMagnetic", &hdgM},
  {"navigation.magneticVariation", &varM},
  {"navigation.speedThroughWater", &stw},
  {"navigation.speedOverGround", &sog},
  {"navigation.courseOverGroundTrue", &cogT},
  {"environment.wind.speedApparent", &aws},
  {"environment.wind.angleApparent", &awa},
  {"environment.wind.speedTrue", &twsS},
  {"environment.wind.angleTrueWater", &twaS},
  {SK_DEPTH, &depth},
  {SK_BATT1 ".voltage", &bV[0]}, {SK_BATT1 ".current", &bA[0]},
  {SK_BATT2 ".voltage", &bV[1]}, {SK_BATT2 ".current", &bA[1]},
  {SK_BATT3 ".voltage", &bV[2]}, {SK_BATT3 ".current", &bA[2]},
  {SK_ENGINE ".revolutions", &engHz},
  {SK_ENGINE ".temperature", &coolantK},
  {SK_ENGINE ".oilPressure", &oilPa},
  {SK_ENGINE ".runTime", &runS},
  {"environment.water.temperature", &waterK},
  {"environment.outside.temperature", &airK},
  {"environment.inside.relativeHumidity", &humidity},
  {"environment.outside.pressure", &pressurePa},
};
const int NSUBS = sizeof(subs) / sizeof(subs[0]);

void skSubscribe() {
  JsonDocument doc;
  doc["context"] = "vessels.self";
  JsonArray arr = doc["subscribe"].to<JsonArray>();
  for (int i = 0; i < NSUBS; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["path"] = subs[i].path; o["period"] = RATE_MS[cfgRate]; o["policy"] = "fixed";
  }
  for (const char* p : {"environment.sun", "navigation.datetime", "navigation.position"}) {
    JsonObject o = arr.add<JsonObject>();
    o["path"] = p; o["period"] = 10000; o["policy"] = "fixed";
  }
  String s; serializeJson(doc, s);
  ws.sendTXT(s);
}

void skDelta(uint8_t* payload, size_t len) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) return;
  JsonArray updates = doc["updates"];
  if (updates.isNull()) return;
  msgCount++;
  for (JsonObject u : updates) {
    for (JsonObject v : u["values"].as<JsonArray>()) {
      const char* p = v["path"];
      if (!p) continue;
      if (!strcmp(p, "environment.sun")) { strlcpy(sunState, v["value"] | "", sizeof sunState); sunT = millis(); continue; }
      if (!strcmp(p, "navigation.datetime")) {
        int Y, M, D, h, m, sec;
        if (sscanf(v["value"] | "", "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) == 6) {
          gpsUnix = daysFromCivil(Y, M, D) * 86400.0 + h * 3600 + m * 60 + sec; gpsT = millis();
        }
        continue;
      }
      if (!strcmp(p, "navigation.position")) {
        JsonObject o = v["value"];
        if (!o.isNull() && o["latitude"].is<double>()) { posLat = o["latitude"]; posLon = o["longitude"]; posT = millis(); }
        continue;
      }
      if (!v["value"].is<double>()) continue;
      for (int i = 0; i < NSUBS; i++)
        if (!strcmp(p, subs[i].path)) { setV(*subs[i].val, v["value"].as<double>()); break; }
    }
  }
}

void wsEvent(WStype_t type, uint8_t* payload, size_t len) {
  if (type == WStype_CONNECTED) { skConnected = true; Serial.println("Signal K connected"); skSubscribe(); }
  else if (type == WStype_DISCONNECTED) { if (skConnected) Serial.println("Signal K disconnected"); skConnected = false; }
  else if (type == WStype_TEXT) skDelta(payload, len);
}

void wifiConnect() {
  Serial.printf("WiFi '%s', Signal K %s:%u\n", cfgSsid, cfgHost, cfgPort);
  ws.disconnect();
  WiFi.disconnect();
  if (cfgSsid[0]) WiFi.begin(cfgSsid, cfgPass);
  ws.begin(cfgHost, cfgPort, "/signalk/v1/stream?subscribe=none");
}

// ======================= NMEA 2000 (CAN) =======================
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
    // LISTEN_ONLY: the controller never drives the bus -- not even ACK bits -- so a fault
    // in this display can't disturb the NMEA 2000 network.
    twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(txPin, rxPin, TWAI_MODE_LISTEN_ONLY);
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

void HandleN2k(const tN2kMsg& m) {
  msgCount++;
  unsigned char sid, inst; double a, b;
  switch (m.PGN) {
    case 127250: {  // heading
      tN2kHeadingReference ref; double dev, v;
      if (ParseN2kHeading(m, sid, a, dev, v, ref)) {
        if (ref == N2khr_true) setV(hdgT, a); else setV(hdgM, a);
        setV(varM, v);
      }
    } break;
    case 127258: {  // magnetic variation
      tN2kMagneticVariation src; uint16_t days;
      if (ParseN2kMagneticVariation(m, sid, src, days, a)) setV(varM, a);
    } break;
    case 128259: {  // speed through water
      tN2kSpeedWaterReferenceType swrt;
      if (ParseN2kBoatSpeed(m, sid, a, b, swrt)) setV(stw, a);
    } break;
    case 129026: {  // COG / SOG
      tN2kHeadingReference ref;
      if (ParseN2kCOGSOGRapid(m, sid, ref, a, b)) { if (ref == N2khr_true) setV(cogT, a); setV(sog, b); }
    } break;
    case 129025:    // position
      if (ParseN2kPositionRapid(m, a, b) && !N2kIsNA(a)) { posLat = a; posLon = b; posT = millis(); }
      break;
    case 126992: {  // system time
      uint16_t days; tN2kTimeSource src;
      if (ParseN2kSystemTime(m, sid, days, a, src) && !N2kIsNA(a) && days != N2kUInt16NA) {
        gpsUnix = days * 86400.0 + a; gpsT = millis();
      }
    } break;
    case 128267:    // depth (+ transducer offset)
      if (ParseN2kWaterDepth(m, sid, a, b)) { if (!N2kIsNA(a) && !N2kIsNA(b)) a += b; setV(depth, a); }
      break;
    case 130306: {  // wind
      tN2kWindReference ref;
      if (ParseN2kWindSpeed(m, sid, a, b, ref)) {
        if (ref == N2kWind_Apparent) { setV(aws, a); setV(awa, b); }
        else if (ref == N2kWind_True_water) { setV(twsS, a); setV(twaS, b); }
      }
    } break;
    case 127488: {  // engine rapid (rpm -> rev/s, same as Signal K)
      int8_t trim;
      if (ParseN2kEngineParamRapid(m, inst, a, b, trim) && inst == N2K_ENGINE_INST && !N2kIsNA(a)) setV(engHz, a / 60.0);
    } break;
    case 127489: {  // engine dynamic
      double oilT, alt, fuel, hrs, coolP, fuelP; int8_t load, torque;
      tN2kEngineDiscreteStatus1 s1; tN2kEngineDiscreteStatus2 s2;
      if (ParseN2kEngineDynamicParam(m, inst, a, oilT, b, alt, fuel, hrs, coolP, fuelP, load, torque, s1, s2)
          && inst == N2K_ENGINE_INST) { setV(oilPa, a); setV(coolantK, b); setV(runS, hrs); }
    } break;
    case 127508: {  // battery status
      double cur, tmp;
      if (ParseN2kDCBatStatus(m, inst, a, cur, tmp, sid))
        for (int i = 0; i < 3; i++) if (inst == N2K_BATT_INST[i]) { setV(bV[i], a); setV(bA[i], cur); }
    } break;
    case 130310: {  // outside environment
      double pres;
      if (ParseN2kOutsideEnvironmentalParameters(m, sid, a, b, pres)) { setV(waterK, a); setV(airK, b); setV(pressurePa, pres); }
    } break;
    case 130312:
    case 130316: {  // temperature by source: 0 sea, 1 outside
      tN2kTempSource src; double setT;
      bool ok = (m.PGN == 130312) ? ParseN2kTemperature(m, sid, inst, src, a, setT)
                                  : ParseN2kTemperatureExt(m, sid, inst, src, a, setT);
      if (ok) { if ((int)src == 0) setV(waterK, a); else if ((int)src == 1) setV(airK, a); }
    } break;
    case 130313: {  // humidity (%) -> ratio
      tN2kHumiditySource src;
      if (ParseN2kHumidity(m, sid, inst, src, a) && !N2kIsNA(a)) setV(humidity, a / 100.0);
    } break;
    case 130314: {  // pressure
      tN2kPressureSource src;
      if (ParseN2kPressure(m, sid, inst, src, a)) setV(pressurePa, a);
    } break;
  }
}

// ======================= BOARD DRIVERS =======================
#define I2C_SDA 8
#define I2C_SCL 9
#define TOUCH_INT 4
#define LCD_W 800
#define LCD_H 480

// CH422G: EXIO1 touch reset, EXIO2 backlight, EXIO3 LCD reset (4.3), EXIO5 USB/CAN select (4.3)
// On the 4.3B, EXIO0 and EXIO5 are digital inputs -- keep them released (high).
#define CH422G_MODE 0x24
#define CH422G_OUT  0x38
#if BOARD_43B
const uint8_t EXIO_KEEP_HIGH = 0x21;
#else
const uint8_t EXIO_KEEP_HIGH = 0x00;
#endif
uint8_t exioState = 0;
void exioWrite(uint8_t bit, bool on) {
  if (on) exioState |= (1 << bit); else exioState &= ~(1 << bit);
  Wire.beginTransmission(CH422G_OUT); Wire.write(exioState | EXIO_KEEP_HIGH); Wire.endTransmission();
}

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
  Wire.beginTransmission(CH422G_MODE); Wire.write(0x01); Wire.endTransmission();   // outputs on
  exioState = 0; exioWrite(1, false);
  pinMode(TOUCH_INT, OUTPUT); digitalWrite(TOUCH_INT, LOW);   // INT low during reset -> GT911 0x5D
  delay(20);
  exioWrite(3, true);   // LCD out of reset
  exioWrite(1, true);   // touch out of reset
  delay(60);
  pinMode(TOUCH_INT, INPUT);
  delay(50);
  uint8_t id[4];
  if (!gtRead(0x8140, id, 4)) gtAddr = 0x14;
  Serial.printf("GT911 at 0x%02X\n", gtAddr);
  Serial.printf("PSRAM: %s, %u bytes free\n", psramFound() ? "found" : "NOT FOUND", (unsigned)ESP.getFreePsram());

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
  cfg.bounce_buffer_size_px = LCD_W * 10;
#else
  cfg.bounce_buffer_size_px = 0;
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
  static uint16_t line[LCD_W];
  const uint16_t colors[] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000};
  for (int band = 0; band < 5; band++) {
    for (int x = 0; x < LCD_W; x++) line[x] = colors[band];
    for (int y = band * (LCD_H / 5); y < (band + 1) * (LCD_H / 5); y++)
      esp_lcd_panel_draw_bitmap(panel, 0, y, LCD_W, y + 1, line);
  }
  Serial.println("Test pattern drawn");
  delay(2000);
#endif
}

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
      if (gtRead(0x8150, p, 4)) { lx = p[0] | (p[1] << 8); ly = p[2] | (p[3] << 8); data->state = LV_INDEV_STATE_PR; }
    }
    gtWrite(0x814E, 0);
  }
  data->point.x = lx; data->point.y = ly;
}

void lvglInit() {
  lv_init();
  const size_t n = LCD_W * 30;
  lv_color_t* b1 = (lv_color_t*)heap_caps_malloc(n * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  lv_color_t* b2 = (lv_color_t*)heap_caps_malloc(n * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  if (!b1) { Serial.println("ERROR: no RAM for LVGL draw buffer"); while (1) delay(1000); }
  lv_disp_draw_buf_init(&drawBuf, b1, b2, n);
  lv_disp_drv_init(&dispDrv);
  dispDrv.hor_res = LCD_W; dispDrv.ver_res = LCD_H;
  dispDrv.flush_cb = flushCb; dispDrv.draw_buf = &drawBuf;
  lv_disp_drv_register(&dispDrv);
  lv_indev_drv_init(&indevDrv);
  indevDrv.type = LV_INDEV_TYPE_POINTER; indevDrv.read_cb = touchCb;
  lv_indev_drv_register(&indevDrv);
}

// ======================= THEME =======================
struct Theme { uint32_t screen, tile, title, value, unit, ring, tick, bar, dotOff; };
const Theme DARK  = {0x000000, 0x101820, 0x8AA4B8, 0xFFFFFF, 0x8AA4B8, 0x5A6B78, 0x8AA4B8, 0x161C22, 0x3A4650};
const Theme LIGHT = {0xE6EBEF, 0xFFFFFF, 0x5A6B78, 0x0B1620, 0x5A6B78, 0x9AA8B3, 0x5A6B78, 0xD5DCE2, 0xAAB6C0};
const Theme* th = &DARK;

bool wantDark() {
  if (mode == DAY) return false;
  if (mode == NIGHT) return true;
  if (sunT && millis() - sunT < 15UL * 60 * 1000)
    return strcmp(sunState, "day") && strcmp(sunState, "sunrise") && strcmp(sunState, "sunset");
  if (!isnan(gpsUnix) && !isnan(posLat) && millis() - gpsT < 3600000UL) {
    double el = sunElevationDeg(posLat, posLon, gpsUnix + (millis() - gpsT) / 1000.0);
    return (th == &DARK) ? el < 0 : el < -3;   // hysteresis
  }
  return th == &DARK;
}

// ======================= UI: pages =======================
const lv_color_t RED = lv_color_hex(0xFF3B30), GREEN = lv_color_hex(0x34C759), AMBER = lv_color_hex(0xF5A623),
                 ACCENT = lv_color_hex(0x378ADD);
#define BAR_H 44
#define PAGE_H (LCD_H - BAR_H)
#define NPAGES 4
const char* PAGE_NAMES[NPAGES] = {"Boat", "Electrical", "Engine", "Temperature"};

lv_obj_t* pages[NPAGES];
int curPage = 0;
lv_obj_t *bar, *pageLbl, *dots[NPAGES], *gearBtn;
lv_obj_t *compass, *hdgLbl, *hdgSub;

Tile tiles[24]; int nTiles = 0;
Tile *tBsp, *tTws, *tTwa, *tDep;
Tile *tBV[3], *tBA[3];
Tile *tRpm, *tCool, *tOil, *tHrs, *tAir, *tHum, *tPres, *tWat;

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

lv_obj_t* makePage() {
  lv_obj_t* p = lv_obj_create(lv_scr_act());
  lv_obj_set_pos(p, 0, 0);
  lv_obj_set_size(p, LCD_W, PAGE_H);
  lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(p, 0, 0);
  lv_obj_set_style_border_width(p, 0, 0);
  lv_obj_set_style_radius(p, 0, 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_TRANSP, 0);
  lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
  return p;
}

void showPage(int i) {
  curPage = (i + NPAGES) % NPAGES;              // wrap around both ways
  for (int k = 0; k < NPAGES; k++) {
    if (k == curPage) lv_obj_clear_flag(pages[k], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(pages[k], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(dots[k], k == curPage ? ACCENT : lv_color_hex(th->dotOff), 0);
  }
  lv_label_set_text(pageLbl, PAGE_NAMES[curPage]);
}

lv_obj_t* setupScr;   // forward: the setup overlay
void onGesture(lv_event_t*) {
  if (!lv_obj_has_flag(setupScr, LV_OBJ_FLAG_HIDDEN)) return;   // no swiping while in Setup
  lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_get_act());
  if (d == LV_DIR_LEFT) showPage(curPage + 1);
  else if (d == LV_DIR_RIGHT) showPage(curPage - 1);
}
void onBarTap(lv_event_t*) { showPage(curPage + 1); }   // tap the page name/dots = next page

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

// Heading-up steer display in the style of a B&G Triton: the rose rotates so the boat's
// heading is always at the top; red/green close-hauled sectors; "T" true-wind marker.
const lv_color_t BAND = lv_color_hex(0x3A4048), WIND_BLUE = lv_color_hex(0x2F6FD6);
const float SECTOR_IN = 20, SECTOR_OUT = 60;   // close-hauled sector, degrees off the bow

static inline uint16_t lvAng(float screenDeg) {   // screen bearing (0 = up, cw) -> LVGL arc angle
  float a = fmodf(screenDeg - 90.0f + 720.0f, 360.0f);
  return (uint16_t)a;
}

static void compassDraw(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_target(e);
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  lv_area_t a; lv_obj_get_coords(obj, &a);
  lv_coord_t cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
  float R = lv_area_get_width(&a) / 2.0f - 1;
  const float BW = 44;                       // rose band width
  lv_point_t c = {cx, cy};

  bool isTrue; double hdg = headingDeg(isTrue);
  float rot = isnan(hdg) ? 0 : (float)hdg;   // rotate rose by heading (north-up if unknown)

  // gray rose band
  lv_draw_arc_dsc_t arc; lv_draw_arc_dsc_init(&arc);
  arc.color = BAND; arc.width = (lv_coord_t)BW;
  lv_draw_arc(ctx, &arc, &c, (uint16_t)R, 0, 360);

  // close-hauled sectors on the inner edge of the band (fixed to the boat)
  arc.width = 12;
  arc.color = RED;   lv_draw_arc(ctx, &arc, &c, (uint16_t)(R - BW), lvAng(-SECTOR_OUT), lvAng(-SECTOR_IN));
  arc.color = GREEN; lv_draw_arc(ctx, &arc, &c, (uint16_t)(R - BW), lvAng(SECTOR_IN), lvAng(SECTOR_OUT));

  // rotating ticks + labels
  lv_draw_line_dsc_t ln; lv_draw_line_dsc_init(&ln);
  lv_draw_label_dsc_t lb; lv_draw_label_dsc_init(&lb);
  lb.align = LV_TEXT_ALIGN_CENTER;
  const lv_color_t WHITE = lv_color_white();
  for (int b = 0; b < 360; b += 10) {
    float sb = b - rot;                      // where this bearing sits on screen
    bool major = (b % 30) == 0;
    ln.color = WHITE; ln.width = major ? 3 : 2;
    lv_point_t p1 = pol(cx, cy, sb, R - 2), p2 = pol(cx, cy, sb, R - (major ? 12 : 7));
    lv_draw_line(ctx, &ln, &p1, &p2);
    if (major) {
      char txt[4];
      const char* card = b == 0 ? "N" : b == 90 ? "E" : b == 180 ? "S" : b == 270 ? "W" : nullptr;
      if (card) strcpy(txt, card); else snprintf(txt, sizeof txt, "%03d", b);
      lb.font = card ? &lv_font_montserrat_22 : &lv_font_montserrat_14;
      lb.color = (b == 0) ? RED : WHITE;
      lv_point_t q = pol(cx, cy, sb, R - 28);
      lv_coord_t lh = lv_font_get_line_height(lb.font);
      lv_area_t la = {(lv_coord_t)(q.x - 22), (lv_coord_t)(q.y - lh / 2), (lv_coord_t)(q.x + 22), (lv_coord_t)(q.y + lh / 2)};
      lv_draw_label(ctx, &lb, &la, txt, NULL);
    }
  }

  // fixed lubber mark at the top of the band
  tri(ctx, cx, cy, 0, R - BW - 2, R - BW + 14, 5, WHITE);

  // COG (amber), relative to heading
  if (cogT.ok()) tri(ctx, cx, cy, cogT.v * 180 / M_PI - rot, R - BW + 2, R - 4, 4, AMBER);

  // true wind: line from the centre + blue "T" marker on the band
  double tws, twa;
  if (trueWind(tws, twa)) {
    float w = (float)(twa * 180 / M_PI);     // relative to the bow
    ln.color = lv_color_hex(th->tick); ln.width = 3;
    lv_point_t w1 = pol(cx, cy, w, 18), w2 = pol(cx, cy, w, R - BW - 16);
    lv_draw_line(ctx, &ln, &w1, &w2);
    tri(ctx, cx, cy, w, R - BW - 2, R - 2, 9, WIND_BLUE);
    lb.font = &lv_font_montserrat_20; lb.color = WHITE;
    lv_point_t q = pol(cx, cy, w, R - 18);
    lv_area_t la = {(lv_coord_t)(q.x - 12), (lv_coord_t)(q.y - 11), (lv_coord_t)(q.x + 12), (lv_coord_t)(q.y + 11)};
    lv_draw_label(ctx, &lb, &la, "T", NULL);
  }

  // heading box under the lubber mark (the number itself is the hdgLbl label)
  lv_draw_rect_dsc_t box; lv_draw_rect_dsc_init(&box);
  box.bg_color = lv_color_hex(th->screen); box.bg_opa = LV_OPA_COVER;
  box.border_color = lv_color_hex(th->value); box.border_width = 2; box.radius = 4;
  lv_area_t ba = {(lv_coord_t)(cx - 50), (lv_coord_t)(a.y1 + BW + 20), (lv_coord_t)(cx + 50), (lv_coord_t)(a.y1 + BW + 64)};
  lv_draw_rect(ctx, &box, &ba);
}

void onCompassTap(lv_event_t*);   // defined with the setup screen

void buildPages() {
  lv_obj_t* scr = lv_scr_act();
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(scr, onGesture, LV_EVENT_GESTURE, NULL);
  for (int i = 0; i < NPAGES; i++) pages[i] = makePage();

  const int TH = (PAGE_H - 18) / 2;   // tile height for 2-row layouts
  const int Y2 = 12 + TH;

  // Boat: corner tiles + compass
  lv_obj_t* p = pages[0];
  tBsp = addTile(p,   6, 6,  188, TH, "BSPD",  "kn", FONT_BIG);
  tTwa = addTile(p, 606, 6,  188, TH, "TWA",   "",   FONT_BIG);
  tDep = addTile(p,   6, Y2, 188, TH, "DEPTH", "ft", FONT_BIG);
  tTws = addTile(p, 606, Y2, 188, TH, "TWS",   "kn", FONT_BIG);
  compass = lv_obj_create(p);
  lv_obj_set_size(compass, 396, 396);
  lv_obj_set_pos(compass, 202, (PAGE_H - 396) / 2);
  lv_obj_set_style_radius(compass, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(compass, 0, 0);
  lv_obj_clear_flag(compass, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(compass, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(compass, compassDraw, LV_EVENT_DRAW_MAIN_END, NULL);
  lv_obj_add_event_cb(compass, onCompassTap, LV_EVENT_SHORT_CLICKED, NULL);
  hdgLbl = lv_label_create(compass);
  lv_obj_set_style_text_font(hdgLbl, &lv_font_montserrat_28, 0);
  lv_label_set_text(hdgLbl, "---");
  lv_obj_align(hdgLbl, LV_ALIGN_TOP_MID, 0, 44 + 26);
  hdgSub = lv_label_create(compass);
  lv_obj_set_style_text_font(hdgSub, &lv_font_montserrat_20, 0);
  lv_label_set_text(hdgSub, "HDG");
  lv_obj_align(hdgSub, LV_ALIGN_TOP_MID, 0, 44 + 70);

  // Electrical: 3 columns (batteries) x 2 rows (V, A)
  static char titles[6][16];
  for (int i = 0; i < 3; i++) {
    snprintf(titles[i], 16, "%s V", BATT_NAME[i]);
    snprintf(titles[i + 3], 16, "%s A", BATT_NAME[i]);
    tBV[i] = addTile(pages[1], 6 + i * 264, 6,  260, TH, titles[i], "V", FONT_HUGE);
    tBA[i] = addTile(pages[1], 6 + i * 264, Y2, 260, TH, titles[i + 3], "A", FONT_HUGE);
  }

  // Engine and Temperature: 2x2
  auto grid = [&](lv_obj_t* pg, const char* t[4], const char* u[4], Tile** out[4]) {
    for (int i = 0; i < 4; i++)
      *out[i] = addTile(pg, 6 + (i % 2) * 399, (i < 2) ? 6 : Y2, 389, TH, t[i], u[i], FONT_HUGE);
  };
  const char* gT[] = {"RPM", "COOLANT", "OIL PRESS", "HOURS"}; const char* gU[] = {"", "F", "psi", "h"};
  Tile** gO[] = {&tRpm, &tCool, &tOil, &tHrs}; grid(pages[2], gT, gU, gO);
  const char* mT[] = {"AIR", "HUMIDITY", "PRESSURE", "WATER"}; const char* mU[] = {"F", "%", "mbar", "F"};
  Tile** mO[] = {&tAir, &tHum, &tPres, &tWat}; grid(pages[3], mT, mU, mO);

  // Bottom bar: page name (left), dots (center), gear (right)
  bar = lv_obj_create(scr);
  lv_obj_set_pos(bar, 0, PAGE_H);
  lv_obj_set_size(bar, LCD_W, BAR_H);
  lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_radius(bar, 0, 0);
  lv_obj_set_style_pad_all(bar, 0, 0);
  lv_obj_add_event_cb(bar, onBarTap, LV_EVENT_SHORT_CLICKED, NULL);
  pageLbl = lv_label_create(bar);
  lv_obj_set_style_text_font(pageLbl, &lv_font_montserrat_22, 0);
  lv_obj_align(pageLbl, LV_ALIGN_LEFT_MID, 14, 0);
  for (int i = 0; i < NPAGES; i++) {
    dots[i] = lv_obj_create(bar);
    lv_obj_set_size(dots[i], 12, 12);
    lv_obj_set_style_radius(dots[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(dots[i], 0, 0);
    lv_obj_clear_flag(dots[i], LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(dots[i], LV_ALIGN_CENTER, (i - (NPAGES - 1) / 2.0f) * 24, 0);
  }
}

// ======================= UI: Setup screen (gear) =======================
lv_obj_t *wifiGroup, *taSsid, *taPass, *taHost, *taPort, *kb, *scanDd, *statusLbl;
lv_obj_t *srcM, *rateM, *modeM;
lv_obj_t* setupLabels[10]; int nSetupLabels = 0;
uint8_t pendingSource = SRC_WIFI;
const char* SRC_MAP[]  = {"WiFi / Signal K", "NMEA 2000 / CAN", ""};
const char* RATE_MAP[] = {"1 Hz", "2 Hz", "4 Hz", "10 Hz", ""};
const char* MODE_MAP[] = {"Auto", "Day", "Night", ""};
lv_timer_t* refreshTimer;

void hideKeyboard() { lv_keyboard_set_textarea(kb, NULL); lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN); }

void openSetup() {
  pendingSource = cfgSource;
  lv_btnmatrix_set_btn_ctrl(srcM, pendingSource, LV_BTNMATRIX_CTRL_CHECKED);
  if (pendingSource == SRC_WIFI) lv_obj_clear_flag(wifiGroup, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(wifiGroup, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(setupScr, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(setupScr);
}
void closeSetup() { hideKeyboard(); lv_obj_add_flag(scanDd, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(setupScr, LV_OBJ_FLAG_HIDDEN); }
void onGear(lv_event_t*)  { openSetup(); }
void onClose(lv_event_t*) { closeSetup(); }

void setMode(uint8_t m) {
  mode = (Mode)m;
  lv_btnmatrix_set_btn_ctrl(modeM, mode, LV_BTNMATRIX_CTRL_CHECKED);
  saveSettings();
}
void onCompassTap(lv_event_t*) { setMode((mode + 1) % 3); }

void onTaFocus(lv_event_t* e) {
  lv_obj_t* ta = lv_event_get_target(e);
  lv_keyboard_set_textarea(kb, ta);
  lv_keyboard_set_mode(kb, ta == taPort ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
  lv_obj_clear_flag(kb, LV_OBJ_FLAG_HIDDEN);
}
void onKbDone(lv_event_t*) { hideKeyboard(); }

void onSource(lv_event_t* e) {
  uint16_t id = lv_btnmatrix_get_selected_btn(lv_event_get_target(e));
  if (id > SRC_CAN) return;
  pendingSource = id;
  if (pendingSource == SRC_WIFI) lv_obj_clear_flag(wifiGroup, LV_OBJ_FLAG_HIDDEN);
  else { lv_obj_add_flag(wifiGroup, LV_OBJ_FLAG_HIDDEN); hideKeyboard(); }
}
void onRate(lv_event_t* e) {
  uint16_t id = lv_btnmatrix_get_selected_btn(lv_event_get_target(e));
  if (id > 3) return;
  cfgRate = id;
  lv_timer_set_period(refreshTimer, RATE_MS[cfgRate]);
  if (cfgSource == SRC_WIFI && skConnected) skSubscribe();   // ask Signal K for the new rate
  saveSettings();
}
void onMode(lv_event_t* e) {
  uint16_t id = lv_btnmatrix_get_selected_btn(lv_event_get_target(e));
  if (id <= NIGHT) setMode(id);
}

void onSave(lv_event_t*) {
  hideKeyboard();
  strlcpy(cfgSsid, lv_textarea_get_text(taSsid), sizeof cfgSsid);
  strlcpy(cfgPass, lv_textarea_get_text(taPass), sizeof cfgPass);
  strlcpy(cfgHost, lv_textarea_get_text(taHost), sizeof cfgHost);
  int port = atoi(lv_textarea_get_text(taPort));
  cfgPort = (port > 0 && port < 65536) ? port : DEFAULT_PORT;
  bool sourceChanged = pendingSource != cfgSource;
  cfgSource = pendingSource;
  saveSettings();
  if (sourceChanged) {
    lv_label_set_text(statusLbl, "Saved. Restarting with the new data source...");
    lv_refr_now(NULL);
    delay(800);
    ESP.restart();
  }
  if (cfgSource == SRC_WIFI) { wifiConnect(); lv_label_set_text(statusLbl, "Saved. Connecting..."); }
  else lv_label_set_text(statusLbl, "Saved.");
}

void onScan(lv_event_t*) {
  hideKeyboard();
  lv_label_set_text(statusLbl, "Scanning...");
  lv_refr_now(NULL);
  int n = WiFi.scanNetworks();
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

// Find a Signal K server on the network (it advertises _signalk-ws._tcp over mDNS)
bool mdnsStarted = false;
void onFind(lv_event_t*) {
  hideKeyboard();
  if (!WiFi.isConnected()) { lv_label_set_text(statusLbl, "Connect to WiFi first (Save & connect)"); return; }
  lv_label_set_text(statusLbl, "Looking for Signal K...");
  lv_refr_now(NULL);
  if (!mdnsStarted) mdnsStarted = MDNS.begin("marine-display");
  int n = MDNS.queryService("signalk-ws", "tcp");
  if (n <= 0) { lv_label_set_text(statusLbl, "No Signal K server found. Enter host and port by hand."); return; }
  char portStr[8]; snprintf(portStr, sizeof portStr, "%u", MDNS.port(0));
  lv_textarea_set_text(taHost, MDNS.address(0).toString().c_str());
  lv_textarea_set_text(taPort, portStr);
  lv_label_set_text_fmt(statusLbl, "Found %s. Tap Save to connect.", MDNS.hostname(0).c_str());
}

lv_obj_t* sLabel(lv_obj_t* parent, const char* text, int x, int y) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
  lv_obj_set_pos(l, x, y);
  setupLabels[nSetupLabels++] = l;
  return l;
}
lv_obj_t* sField(lv_obj_t* parent, const char* value, int x, int y, int w) {
  lv_obj_t* ta = lv_textarea_create(parent);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_text(ta, value);
  lv_obj_set_style_text_font(ta, &lv_font_montserrat_20, 0);
  lv_obj_set_size(ta, w, 46);
  lv_obj_set_pos(ta, x, y);
  lv_obj_add_event_cb(ta, onTaFocus, LV_EVENT_FOCUSED, NULL);
  lv_obj_add_event_cb(ta, onTaFocus, LV_EVENT_CLICKED, NULL);
  return ta;
}
lv_obj_t* sButton(lv_obj_t* parent, const char* text, int x, int y, int w, lv_event_cb_t cb) {
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, w, 46);
  lv_obj_set_pos(b, x, y);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  return b;
}
lv_obj_t* sChoice(lv_obj_t* parent, const char** map, int sel, int x, int y, int w, lv_event_cb_t cb) {
  lv_obj_t* m = lv_btnmatrix_create(parent);
  lv_btnmatrix_set_map(m, map);
  lv_btnmatrix_set_btn_ctrl_all(m, LV_BTNMATRIX_CTRL_CHECKABLE);
  lv_btnmatrix_set_one_checked(m, true);
  lv_btnmatrix_set_btn_ctrl(m, sel, LV_BTNMATRIX_CTRL_CHECKED);
  lv_obj_set_size(m, w, 50);
  lv_obj_set_pos(m, x, y);
  lv_obj_set_style_pad_all(m, 4, 0);
  lv_obj_set_style_text_font(m, &lv_font_montserrat_20, 0);
  lv_obj_add_event_cb(m, cb, LV_EVENT_VALUE_CHANGED, NULL);
  return m;
}

void buildSetup() {
  // gear button on the bottom bar
  gearBtn = lv_btn_create(bar);
  lv_obj_set_size(gearBtn, 64, 38);
  lv_obj_align(gearBtn, LV_ALIGN_RIGHT_MID, -6, 0);
  lv_obj_t* g = lv_label_create(gearBtn);
  lv_label_set_text(g, LV_SYMBOL_SETTINGS);
  lv_obj_set_style_text_font(g, &lv_font_montserrat_22, 0);
  lv_obj_center(g);
  lv_obj_add_event_cb(gearBtn, onGear, LV_EVENT_CLICKED, NULL);

  // full-screen overlay, hidden until the gear is tapped
  setupScr = lv_obj_create(lv_scr_act());
  lv_obj_set_pos(setupScr, 0, 0);
  lv_obj_set_size(setupScr, LCD_W, LCD_H);
  lv_obj_clear_flag(setupScr, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_set_style_border_width(setupScr, 0, 0);
  lv_obj_set_style_radius(setupScr, 0, 0);
  lv_obj_set_style_pad_all(setupScr, 0, 0);
  lv_obj_add_flag(setupScr, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* title = lv_label_create(setupScr);
  lv_label_set_text(title, LV_SYMBOL_SETTINGS "  Setup");
  lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
  lv_obj_set_pos(title, 14, 10);
  setupLabels[nSetupLabels++] = title;
  sButton(setupScr, LV_SYMBOL_CLOSE, 726, 6, 64, onClose);

  sLabel(setupScr, "Source", 14, 66);
  srcM = sChoice(setupScr, SRC_MAP, cfgSource, 120, 54, 440, onSource);
  sButton(setupScr, LV_SYMBOL_SAVE "  Save", 600, 56, 190, onSave);

  // WiFi / Signal K fields (hidden when the source is CAN)
  wifiGroup = lv_obj_create(setupScr);
  lv_obj_set_pos(wifiGroup, 0, 112);
  lv_obj_set_size(wifiGroup, LCD_W, 160);
  lv_obj_clear_flag(wifiGroup, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(wifiGroup, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(wifiGroup, 0, 0);
  lv_obj_set_style_pad_all(wifiGroup, 0, 0);
  char portStr[8]; snprintf(portStr, sizeof portStr, "%u", cfgPort);
  sLabel(wifiGroup, "WiFi",     14, 12);  taSsid = sField(wifiGroup, cfgSsid, 120, 0,   330);
  sButton(wifiGroup, LV_SYMBOL_WIFI " Scan", 460, 0, 130, onScan);
  sLabel(wifiGroup, "Password", 14, 64);  taPass = sField(wifiGroup, cfgPass, 120, 52,  330);
  sLabel(wifiGroup, "SK host",  14, 116); taHost = sField(wifiGroup, cfgHost, 120, 104, 230);
  taPort = sField(wifiGroup, portStr, 360, 104, 90);
  sButton(wifiGroup, LV_SYMBOL_GPS " Find", 460, 104, 130, onFind);
  lv_textarea_set_password_mode(taPass, true);
  lv_textarea_set_accepted_chars(taPort, "0123456789");
  lv_textarea_set_max_length(taPort, 5);
  scanDd = lv_dropdown_create(wifiGroup);
  lv_obj_set_pos(scanDd, 600, 0);
  lv_obj_set_width(scanDd, 190);
  lv_obj_set_style_text_font(scanDd, &lv_font_montserrat_20, 0);
  lv_obj_add_flag(scanDd, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(scanDd, onScanPick, LV_EVENT_VALUE_CHANGED, NULL);

  sLabel(setupScr, "Update", 14, 300);
  rateM = sChoice(setupScr, RATE_MAP, cfgRate, 120, 288, 330, onRate);
  sLabel(setupScr, "Theme", 470, 300);
  modeM = sChoice(setupScr, MODE_MAP, mode, 550, 288, 240, onMode);

  statusLbl = lv_label_create(setupScr);
  lv_obj_set_style_text_font(statusLbl, &lv_font_montserrat_20, 0);
  lv_obj_set_pos(statusLbl, 14, 360);
  lv_obj_set_width(statusLbl, 772);
  lv_label_set_text(statusLbl, "");
  setupLabels[nSetupLabels++] = statusLbl;

  kb = lv_keyboard_create(lv_layer_top());
  lv_obj_set_size(kb, LCD_W, 210);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_text_font(kb, &lv_font_montserrat_20, 0);
  lv_obj_add_event_cb(kb, onKbDone, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(kb, onKbDone, LV_EVENT_CANCEL, NULL);
  lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

// ======================= THEME APPLY + REFRESH =======================
void applyTheme() {
  lv_color_t scr = lv_color_hex(th->screen), tile = lv_color_hex(th->tile);
  lv_obj_set_style_bg_color(lv_scr_act(), scr, 0);
  for (int i = 0; i < nTiles; i++) {
    lv_obj_set_style_bg_color(tiles[i].box, tile, 0);
    lv_obj_set_style_text_color(tiles[i].title, lv_color_hex(th->title), 0);
    lv_obj_set_style_text_color(tiles[i].val, lv_color_hex(th->value), 0);
    lv_obj_set_style_text_color(tiles[i].unit, lv_color_hex(th->unit), 0);
  }
  lv_obj_set_style_bg_color(compass, tile, 0);
  lv_obj_set_style_text_color(hdgLbl, lv_color_hex(th->value), 0);
  lv_obj_set_style_text_color(hdgSub, lv_color_hex(th->title), 0);
  lv_obj_set_style_bg_color(bar, lv_color_hex(th->bar), 0);
  lv_obj_set_style_text_color(pageLbl, lv_color_hex(th->value), 0);
  lv_obj_set_style_bg_color(setupScr, scr, 0);
  for (int i = 0; i < nSetupLabels; i++) lv_obj_set_style_text_color(setupLabels[i], lv_color_hex(th->value), 0);
  showPage(curPage);   // recolor dots
  lv_obj_invalidate(compass);
}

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
  lv_label_set_text(tBsp->title, stw.ok() ? "BSPD" : "SOG");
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
    lv_label_set_text_fmt(hdgLbl, "%03.0f", fmod(hdg + 720.0, 360.0));
    lv_label_set_text(hdgSub, usingCog ? "COG  T" : (isTrue ? "HDG  T" : "HDG  M"));
  } else { lv_label_set_text(hdgLbl, "---"); lv_label_set_text(hdgSub, "HDG"); }
  if (curPage == 0) lv_obj_invalidate(compass);

  // Electrical
  for (int i = 0; i < 3; i++) { setVal(tBV[i], bV[i], 1, 0, "%.2f"); setVal(tBA[i], bA[i], 1, 0, "%.2f"); }
  // Engine
  setVal(tRpm,  engHz,    60, 0, "%.0f");
  setVal(tCool, coolantK, K2F_S, K2F_O, "%.0f\xC2\xB0");
  setVal(tOil,  oilPa,    1.0 / 6894.76, 0, "%.0f");
  setVal(tHrs,  runS,     1.0 / 3600, 0, "%.0f");
  // Temperature
  setVal(tAir,  airK,       K2F_S, K2F_O, "%.1f\xC2\xB0");
  setVal(tHum,  humidity,   100,   0,     "%.0f");
  setVal(tPres, pressurePa, 0.01,  0,     "%.1f");
  setVal(tWat,  waterK,     K2F_S, K2F_O, "%.0f\xC2\xB0");

  // Setup status line (once a second, only while Setup is open)
  static uint32_t lastStatus = 0, lastCount = 0;
  if (!lv_obj_has_flag(setupScr, LV_OBJ_FLAG_HIDDEN) && millis() - lastStatus >= 1000) {
    uint32_t rate = (msgCount - lastCount) * 1000 / (millis() - lastStatus + 1);
    lastCount = msgCount; lastStatus = millis();
    if (cfgSource == SRC_CAN)
      lv_label_set_text_fmt(statusLbl, "NMEA 2000: %lu msg/s on CAN (GPIO %d/%d)", (unsigned long)rate, CAN_TX_PIN, CAN_RX_PIN);
    else if (WiFi.isConnected())
      lv_label_set_text_fmt(statusLbl, "WiFi: %s  (%d dBm)\nSignal K %s:%u  %s", WiFi.localIP().toString().c_str(),
                            WiFi.RSSI(), cfgHost, cfgPort, skConnected ? "connected" : "not connected");
    else
      lv_label_set_text_fmt(statusLbl, "WiFi: not connected to '%s'", cfgSsid);
  }
}

// ======================= SETUP / LOOP =======================
void startSource() {
  if (cfgSource == SRC_WIFI) {
    Serial.println("Source: WiFi / Signal K");
    WiFi.persistent(false);        // never write WiFi config to flash
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    ws.onEvent(wsEvent);
    ws.setReconnectInterval(3000);
    wifiConnect();
  } else {
    Serial.println("Source: NMEA 2000 / CAN");
    WiFi.mode(WIFI_OFF);
#if !BOARD_43B
    exioWrite(5, true);            // 4.3: route GPIO19/20 to the CAN transceiver (native USB port off)
#endif
    NMEA2000.SetN2kCANMsgBufSize(8);
    NMEA2000.SetMode(tNMEA2000::N2km_ListenOnly);
    NMEA2000.EnableForward(false);
    NMEA2000.SetMsgHandler(HandleN2k);
    if (!NMEA2000.Open()) Serial.println("CAN open failed - check pins");
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("Marine display starting");
  loadSettings();
  boardInit();
  lvglInit();      Serial.println("LVGL started");
  buildPages();
  buildSetup();    Serial.println("UI built");
  applyTheme();
  showPage(0);
  refreshTimer = lv_timer_create(refreshUi, RATE_MS[cfgRate], NULL);
  startSource();
  if (cfgSource == SRC_WIFI && !cfgSsid[0]) openSetup();   // first run
  Serial.println("Setup done");
}

void loop() {
  if (cfgSource == SRC_WIFI) ws.loop();
  else {
    NMEA2000.ParseMessages();
    static uint32_t lastBus = 0;
    if (millis() - lastBus > 1000) { lastBus = millis(); NMEA2000.checkBus(); }
  }
  static uint32_t lastLog = 0;
  if (millis() - lastLog > 5000) {
    lastLog = millis();
    if (cfgSource == SRC_WIFI)
      Serial.printf("WiFi %s  IP %s  RSSI %d  SK %s\n", WiFi.isConnected() ? "up" : "down",
                    WiFi.localIP().toString().c_str(), WiFi.RSSI(), skConnected ? "connected" : "--");
    else
      Serial.printf("CAN messages so far: %lu\n", (unsigned long)msgCount);
  }
  lv_timer_handler();
  delay(1);
}
