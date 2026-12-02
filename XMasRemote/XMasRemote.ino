// XMasRemote — touch-screen remote for the XMasLights_v2 light controller.
// Board: E32R35T (3.5" ESP32-32E, ST7796 480x320, XPT2046 resistive touch). Display setup in Display.h.
//
// The remote finds the lights by mDNS (xmaslights.local) and talks to their JSON API:
//   GET /api/state   and   GET /api/set?on=1&pattern=3&brightness=120
//
// Structure (kept deliberately simple, after v1's threading problems):
//   * loop()  — owns the screen and touch. Never waits on the network.
//   * netTask — owns all HTTP. Polls /api/state every 2 s and sends queued commands.
//   They share one LightsState snapshot behind a mutex, plus a queue of commands.
// Taps update the screen immediately (optimistic) and the next reply from the lights confirms them.
//
// First boot asks you to calibrate the touch screen (tap the four corner arrows). To redo it,
// hold a finger on the screen while the remote starts up.

#include <WiFi.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <ArduinoOTA.h>
#include "Display.h"
#include "wifi_credentials.h"

// ---- Settings ----
const uint32_t POLL_MS = 2000;
const uint32_t HTTP_TIMEOUT_MS = 1500;
const uint32_t DIM_AFTER_MS = 2UL * 60 * 1000;   // dim the backlight after 2 min untouched
const uint8_t BACKLIGHT_ON = 200;
const uint8_t BACKLIGHT_DIM = 12;
const uint8_t MAX_PATTERNS = 8;                  // the grid has room for 8
const uint8_t BRIGHTNESS_LEVELS[] = { 5, 10, 20, 35, 60, 90, 130, 180, 255 };

// ---- Colours (RGB565) ----
const uint16_t C_BG        = 0x0841;
const uint16_t C_HEADER    = 0x0280;   // dark green
const uint16_t C_TEXT      = TFT_WHITE;
const uint16_t C_MUTED     = 0x8C71;
const uint16_t C_BUTTON    = 0x2945;
const uint16_t C_SELECTED  = 0xB800;   // Christmas red
const uint16_t C_ON        = 0x05E0;   // green
const uint16_t C_OFF       = 0x4208;
const uint16_t C_WARN      = 0xFD20;   // orange
const uint16_t C_ERROR     = 0xF800;
const uint16_t C_OK        = 0x07E0;
const uint16_t C_BAR       = 0xFEA0;   // warm white/gold

LGFX lcd;
Preferences prefs;

// ---- Shared state (netTask <-> loop) ----
enum NetStatus : uint8_t { NET_WIFI, NET_LOOKUP, NET_OK, NET_UNREACHABLE };

struct LightsState {
  bool valid = false;                 // have we heard from the lights at all?
  bool on = false;
  uint8_t pattern = 0;
  uint8_t brightness = 60;
  uint32_t autoOffSeconds = 0;
  uint32_t receivedMs = 0;            // millis() when autoOffSeconds was read
  uint8_t numPatterns = 0;
  char names[MAX_PATTERNS][24] = {};
};

// Screen rectangle. Defined up here because the Arduino builder inserts function prototypes
// (including patternRect(), which returns one) above the first function.
struct Rect { int16_t x, y, w, h; bool contains(int16_t px, int16_t py) const {
  return px >= x && px < x + w && py >= y && py < y + h; } };

struct Command {
  char query[48];
  uint32_t seq;
};

SemaphoreHandle_t stateMutex;
QueueHandle_t commandQueue;
LightsState sharedState;              // guarded by stateMutex
uint32_t sharedVersion = 0;           // guarded by stateMutex; bumps on every published state
volatile NetStatus netStatus = NET_WIFI;
volatile uint32_t commandSeq = 0;
volatile bool mdnsReady = false;    // set by loop() once mDNS (and OTA) are running     // bumped by loop() for every command it queues

// ---- Networking task ----
bool fetchState(const IPAddress& ip, const String& path, LightsState& out) {
  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  if (!http.begin(client, ip.toString(), 80, path)) return false;
  int code = http.GET();
  if (code != 200) {
    Serial.printf("GET %s -> %d\n", path.c_str(), code);
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();

  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    Serial.println("Bad JSON from lights");
    return false;
  }
  out.valid = true;
  out.on = doc["on"] | false;
  out.pattern = doc["pattern"] | 0;
  out.brightness = doc["brightness"] | 60;
  out.autoOffSeconds = doc["autoOffSeconds"] | 0;
  out.receivedMs = millis();
  JsonArray names = doc["patterns"].as<JsonArray>();
  out.numPatterns = 0;
  for (JsonVariant v : names) {
    if (out.numPatterns >= MAX_PATTERNS) break;
    strlcpy(out.names[out.numPatterns++], v | "?", sizeof(out.names[0]));
  }
  return true;
}

void netTask(void*) {
  IPAddress lightsIp;
  bool needLookup = true;
  uint8_t failures = 0;
  uint32_t lastPoll = 0;

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      netStatus = NET_WIFI;
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    if (!mdnsReady) {                    // loop() starts mDNS once WiFi is up
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    if (needLookup) {
      if (lightsIp == IPAddress()) netStatus = NET_LOOKUP;
      IPAddress found = MDNS.queryHost(LIGHTS_HOSTNAME, 2000);
      if (found != IPAddress()) {
        if (found != lightsIp) Serial.printf("Lights found at %s\n", found.toString().c_str());
        lightsIp = found;
        needLookup = false;
      } else if (lightsIp == IPAddress()) {
        Serial.println("mDNS lookup failed, retrying");
        netStatus = NET_UNREACHABLE;
        vTaskDelay(pdMS_TO_TICKS(3000));
        continue;
      }
      // else: keep using the last known address
    }

    // Wait for a command, or until the next poll is due.
    uint32_t sincePoll = millis() - lastPoll;
    TickType_t wait = sincePoll >= POLL_MS ? 0 : pdMS_TO_TICKS(POLL_MS - sincePoll);
    Command cmd;
    String path;
    uint32_t seqAtStart;
    if (xQueueReceive(commandQueue, &cmd, wait) == pdTRUE) {
      path = String("/api/set?") + cmd.query;
      seqAtStart = cmd.seq;
    } else {
      path = "/api/state";
      seqAtStart = commandSeq;
    }

    LightsState fresh;
    bool ok = fetchState(lightsIp, path, fresh);
    lastPoll = millis();

    if (ok) {
      failures = 0;
      netStatus = NET_OK;
      // Publish only if no newer command was queued meanwhile; otherwise this reply is older than
      // what the screen already shows, and publishing it would make the screen flick back.
      if (seqAtStart == commandSeq) {
        xSemaphoreTake(stateMutex, portMAX_DELAY);
        sharedState = fresh;
        sharedVersion++;
        xSemaphoreGive(stateMutex);
      }
    } else if (++failures >= 3) {
      netStatus = NET_UNREACHABLE;
      needLookup = true;     // the lights may have a new address
    }
  }
}

// ---- UI state (loop() only) ----
LightsState ui;                // what the screen shows (shared state + optimistic edits)
uint32_t seenVersion = 0;
uint32_t lastTouchMs = 0;
bool dimmed = false;
bool wasTouching = false;

// What is currently drawn, so only changed parts get redrawn.
struct Drawn {
  bool init = false;
  NetStatus net;
  bool valid, on;
  uint8_t pattern, brightness, numPatterns;
  uint32_t autoOffMinutes;
} drawn;

void sendCommand(const char* fmt, int value, int value2 = -1) {
  Command cmd;
  snprintf(cmd.query, sizeof(cmd.query), fmt, value, value2);
  commandSeq = commandSeq + 1;
  cmd.seq = commandSeq;
  if (xQueueSend(commandQueue, &cmd, 0) != pdTRUE) Serial.println("Command queue full, dropped");
}

// ---- Layout (landscape 480x320) ----

const Rect R_HEADER = { 0, 0, 480, 38 };
const Rect R_POWER  = { 10, 48, 150, 80 };
const Rect R_INFO   = { 172, 48, 298, 80 };
const Rect R_MINUS  = { 10, 262, 64, 50 };
const Rect R_BAR    = { 84, 262, 312, 50 };
const Rect R_PLUS   = { 406, 262, 64, 50 };

Rect patternRect(uint8_t i) {
  const int16_t w = 107, h = 54;
  return { (int16_t)(10 + (i % 4) * (w + 10)), (int16_t)(138 + (i / 4) * (h + 8)), w, h };
}

// ---- Drawing ----
void drawCentered(const Rect& r, const char* text, const lgfx::IFont* font, uint16_t fg, uint16_t bg) {
  lcd.setFont(font);
  lcd.setTextColor(fg, bg);
  lcd.setTextDatum(textdatum_t::middle_center);
  int16_t cx = r.x + r.w / 2, cy = r.y + r.h / 2;
  if (lcd.textWidth(text) <= r.w - 8) {
    lcd.drawString(text, cx, cy);
    return;
  }
  // Too wide: split at the space nearest the middle and draw two lines.
  String s(text);
  int mid = s.length() / 2, best = -1;
  for (int i = 0; i < (int)s.length(); i++)
    if (s[i] == ' ' && (best < 0 || abs(i - mid) < abs(best - mid))) best = i;
  if (best < 0) { lcd.drawString(text, cx, cy); return; }
  int16_t lh = lcd.fontHeight();
  lcd.drawString(s.substring(0, best), cx, cy - lh / 2);
  lcd.drawString(s.substring(best + 1), cx, cy + lh / 2);
}

void drawHeader(NetStatus net) {
  lcd.fillRect(R_HEADER.x, R_HEADER.y, R_HEADER.w, R_HEADER.h, C_HEADER);
  lcd.setFont(&fonts::FreeSansBold12pt7b);
  lcd.setTextColor(C_TEXT, C_HEADER);
  lcd.setTextDatum(textdatum_t::middle_left);
  lcd.drawString("Christmas Lights", 12, R_HEADER.h / 2);

  const char* label;
  uint16_t dot;
  switch (net) {
    case NET_WIFI:   label = "Joining WiFi";   dot = C_WARN;  break;
    case NET_LOOKUP: label = "Finding lights"; dot = C_WARN;  break;
    case NET_OK:     label = "Connected";      dot = C_OK;    break;
    default:         label = "No reply";       dot = C_ERROR; break;
  }
  lcd.setFont(&fonts::FreeSans9pt7b);
  lcd.setTextDatum(textdatum_t::middle_right);
  lcd.drawString(label, 468, R_HEADER.h / 2);
  lcd.fillCircle(468 - lcd.textWidth(label) - 12, R_HEADER.h / 2, 6, dot);
}

void drawPower(const LightsState& s) {
  uint16_t bg = !s.valid ? C_BUTTON : (s.on ? C_ON : C_OFF);
  lcd.fillRoundRect(R_POWER.x, R_POWER.y, R_POWER.w, R_POWER.h, 10, bg);
  drawCentered(R_POWER, !s.valid ? "--" : (s.on ? "ON" : "OFF"), &fonts::FreeSansBold24pt7b, C_TEXT, bg);
}

uint32_t autoOffMinutesLeft(const LightsState& s) {
  if (!s.on) return 0;
  uint32_t passed = (millis() - s.receivedMs) / 1000;
  uint32_t left = s.autoOffSeconds > passed ? s.autoOffSeconds - passed : 0;
  return (left + 59) / 60;
}

void drawInfo(const LightsState& s) {
  lcd.fillRoundRect(R_INFO.x, R_INFO.y, R_INFO.w, R_INFO.h, 10, C_BUTTON);
  lcd.setTextDatum(textdatum_t::top_left);
  lcd.setFont(&fonts::FreeSansBold12pt7b);
  lcd.setTextColor(C_TEXT, C_BUTTON);
  if (!s.valid) {
    lcd.drawString("Waiting for lights...", R_INFO.x + 14, R_INFO.y + 14);
    lcd.setFont(&fonts::FreeSans9pt7b);
    lcd.setTextColor(C_MUTED, C_BUTTON);
    lcd.drawString(LIGHTS_HOSTNAME ".local", R_INFO.x + 14, R_INFO.y + 48);
    return;
  }
  const char* name = s.pattern < s.numPatterns ? s.names[s.pattern] : "?";
  lcd.drawString(s.on ? name : "Lights are off", R_INFO.x + 14, R_INFO.y + 14);
  lcd.setFont(&fonts::FreeSans9pt7b);
  lcd.setTextColor(C_MUTED, C_BUTTON);
  char line[48];
  if (s.on) {
    uint32_t m = autoOffMinutesLeft(s);
    snprintf(line, sizeof(line), "Auto-off in %lu h %02lu min", (unsigned long)(m / 60), (unsigned long)(m % 60));
  } else {
    snprintf(line, sizeof(line), "Pattern: %s", name);
  }
  lcd.drawString(line, R_INFO.x + 14, R_INFO.y + 50);
}

void drawPatterns(const LightsState& s) {
  for (uint8_t i = 0; i < MAX_PATTERNS; i++) {
    Rect r = patternRect(i);
    if (!s.valid || i >= s.numPatterns) {
      lcd.fillRoundRect(r.x, r.y, r.w, r.h, 8, C_BG);
      if (!s.valid && i < 7) lcd.drawRoundRect(r.x, r.y, r.w, r.h, 8, C_BUTTON);
      continue;
    }
    uint16_t bg = (i == s.pattern) ? C_SELECTED : C_BUTTON;
    lcd.fillRoundRect(r.x, r.y, r.w, r.h, 8, bg);
    drawCentered(r, s.names[i], &fonts::FreeSans9pt7b, C_TEXT, bg);
  }
}

void drawBrightness(const LightsState& s) {
  uint16_t btn = s.valid ? C_BUTTON : C_BG;
  lcd.fillRoundRect(R_MINUS.x, R_MINUS.y, R_MINUS.w, R_MINUS.h, 8, btn);
  lcd.fillRoundRect(R_PLUS.x, R_PLUS.y, R_PLUS.w, R_PLUS.h, 8, btn);
  drawCentered(R_MINUS, "-", &fonts::FreeSansBold18pt7b, C_TEXT, btn);
  drawCentered(R_PLUS, "+", &fonts::FreeSansBold18pt7b, C_TEXT, btn);

  lcd.fillRoundRect(R_BAR.x, R_BAR.y, R_BAR.w, R_BAR.h, 8, C_BUTTON);
  if (!s.valid) return;
  int16_t fillW = (int32_t)(R_BAR.w - 8) * s.brightness / 255;
  if (fillW > 0) lcd.fillRoundRect(R_BAR.x + 4, R_BAR.y + 4, fillW, R_BAR.h - 8, 6, C_BAR);
  char label[24];
  snprintf(label, sizeof(label), "Brightness %d%%", (s.brightness * 100 + 127) / 255);
  lcd.setFont(&fonts::FreeSansBold12pt7b);
  lcd.setTextDatum(textdatum_t::middle_center);
  lcd.setTextColor(TFT_BLACK);       // transparent background: readable over both the bar and the track
  lcd.drawString(label, R_BAR.x + R_BAR.w / 2 + 1, R_BAR.y + R_BAR.h / 2 + 1);
  lcd.setTextColor(C_TEXT);
  lcd.drawString(label, R_BAR.x + R_BAR.w / 2, R_BAR.y + R_BAR.h / 2);
}

void redraw() {
  NetStatus net = netStatus;
  uint32_t mins = autoOffMinutesLeft(ui);
  bool all = !drawn.init;
  bool validChanged = all || drawn.valid != ui.valid;

  if (all || drawn.net != net) drawHeader(net);
  if (validChanged || drawn.on != ui.on) drawPower(ui);
  if (validChanged || drawn.on != ui.on || drawn.pattern != ui.pattern || drawn.autoOffMinutes != mins)
    drawInfo(ui);
  if (validChanged || drawn.pattern != ui.pattern || drawn.numPatterns != ui.numPatterns)
    drawPatterns(ui);
  if (validChanged || drawn.brightness != ui.brightness) drawBrightness(ui);

  drawn = { true, net, ui.valid, ui.on, ui.pattern, ui.brightness, ui.numPatterns, mins };
}

// ---- Touch ----
void onTap(int16_t x, int16_t y) {
  if (!ui.valid) return;   // nothing to control until the lights have answered

  if (R_POWER.contains(x, y)) {
    ui.on = !ui.on;
    if (ui.on) { ui.autoOffSeconds = 5UL * 3600; ui.receivedMs = millis(); }   // refreshed by the next reply
    sendCommand("on=%d", ui.on ? 1 : 0);
    return;
  }
  for (uint8_t i = 0; i < ui.numPatterns; i++) {
    if (patternRect(i).contains(x, y)) {
      ui.pattern = i;
      ui.on = true;          // picking a pattern also turns the lights on
      sendCommand("pattern=%d&on=%d", i, 1);
      return;
    }
  }
  if (R_MINUS.contains(x, y) || R_PLUS.contains(x, y)) {
    bool up = R_PLUS.contains(x, y);
    const uint8_t n = sizeof(BRIGHTNESS_LEVELS);
    uint8_t next = ui.brightness;
    if (up) {
      for (uint8_t i = 0; i < n; i++) if (BRIGHTNESS_LEVELS[i] > ui.brightness) { next = BRIGHTNESS_LEVELS[i]; break; }
    } else {
      for (int i = n - 1; i >= 0; i--) if (BRIGHTNESS_LEVELS[i] < ui.brightness) { next = BRIGHTNESS_LEVELS[i]; break; }
    }
    if (next != ui.brightness) {
      ui.brightness = next;
      sendCommand("brightness=%d", next);
    }
  }
}

void handleTouch() {
  int32_t x, y;
  bool touching = lcd.getTouch(&x, &y);
  if (touching && !wasTouching) {        // act once per press
    lastTouchMs = millis();
    if (dimmed) {                        // first tap only wakes the screen
      dimmed = false;
      lcd.setBrightness(BACKLIGHT_ON);
    } else {
      onTap(x, y);
    }
  }
  if (touching) lastTouchMs = millis();
  wasTouching = touching;

  if (!dimmed && millis() - lastTouchMs > DIM_AFTER_MS) {
    dimmed = true;
    lcd.setBrightness(BACKLIGHT_DIM);
  }
}

// ---- Touch calibration (stored in NVS) ----
void calibrate() {
  lcd.fillScreen(C_BG);
  lcd.setFont(&fonts::FreeSansBold12pt7b);
  lcd.setTextColor(C_TEXT, C_BG);
  lcd.setTextDatum(textdatum_t::middle_center);
  lcd.drawString("Touch calibration", 240, 130);
  lcd.setFont(&fonts::FreeSans9pt7b);
  lcd.drawString("Tap the tip of each arrow as it appears", 240, 170);
  Serial.println("Waiting for touch calibration (tap the four corner arrows on the screen)");
  uint16_t cal[8];
  lcd.calibrateTouch(cal, C_TEXT, C_BG, 20);
  prefs.putBytes("cal", cal, sizeof(cal));
  Serial.println("Touch calibration saved");
}

void setupTouch() {
  uint16_t cal[8];
  bool haveCal = prefs.getBytesLength("cal") == sizeof(cal) && prefs.getBytes("cal", cal, sizeof(cal));
  if (haveCal) {
    lcd.setTouchCalibrate(cal);
    // Finger held on the screen during start-up -> recalibrate.
    int32_t x, y;
    uint32_t until = millis() + 1500;
    lcd.setFont(&fonts::FreeSans9pt7b);
    lcd.setTextColor(C_MUTED, C_BG);
    lcd.setTextDatum(textdatum_t::bottom_center);
    lcd.drawString("Hold the screen now to recalibrate touch", 240, 310);
    bool held = false;
    while (millis() < until) {
      if (lcd.getTouch(&x, &y)) { held = true; break; }
      delay(20);
    }
    if (!held) return;
  }
  calibrate();
}

// ---- Over-the-air updates ----
// Upload new remote firmware over WiFi: in the Arduino IDE pick the "xmasremote" network port, or
// arduino-cli upload -p xmasremote.local --protocol network --upload-field password=<OTA_PASSWORD>.
void drawOtaProgress(unsigned int done, unsigned int total) {
  const int16_t x = 40, y = 170, w = 400, h = 24;
  lcd.drawRect(x, y, w, h, C_TEXT);
  lcd.fillRect(x + 2, y + 2, (int32_t)(w - 4) * done / total, h - 4, C_ON);
}

void setupOta() {
  ArduinoOTA.setHostname("xmasremote");
  ArduinoOTA.setMdnsEnabled(false);          // started in startNetworkServices()
  if (strlen(OTA_PASSWORD) > 0) ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([] {
    disableLoopWDT();                        // the upload runs inside ArduinoOTA.handle()
    lcd.setBrightness(BACKLIGHT_ON);
    lcd.fillScreen(C_BG);
    lcd.setFont(&fonts::FreeSansBold12pt7b);
    lcd.setTextColor(C_TEXT, C_BG);
    lcd.setTextDatum(textdatum_t::middle_center);
    lcd.drawString("Updating remote...", 240, 130);
    Serial.println("OTA update starting");
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    static uint32_t last = 0;
    if (millis() - last > 250 || done == total) { last = millis(); drawOtaProgress(done, total); }
  });
  ArduinoOTA.onEnd([] { Serial.println("OTA update done, rebooting"); });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("OTA update failed (error %u)\n", error);
    lcd.fillScreen(C_BG);
    drawn.init = false;                      // redraw the whole UI
    enableLoopWDT();
  });
  ArduinoOTA.begin();
  Serial.println("OTA updates enabled");
}

// Runs in loop() once WiFi first connects: mDNS (used by netTask to find the lights) and OTA.
void startNetworkServices() {
  if (mdnsReady || WiFi.status() != WL_CONNECTED) return;
  if (!MDNS.begin("xmasremote")) return;     // try again next loop
  MDNS.enableArduino(3232, strlen(OTA_PASSWORD) > 0);
  setupOta();
  mdnsReady = true;
}

// ---- Arduino ----
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\nXMasRemote starting");

  lcd.init();
  lcd.setRotation(1);                    // landscape, 480x320
  lcd.setBrightness(BACKLIGHT_ON);
  lcd.fillScreen(C_BG);
  Serial.printf("Display %dx%d\n", lcd.width(), lcd.height());

  prefs.begin("remote", false);
  setupTouch();
  lcd.fillScreen(C_BG);

  stateMutex = xSemaphoreCreateMutex();
  commandQueue = xQueueCreate(8, sizeof(Command));

  WiFi.mode(WIFI_STA);
  WiFi.setHostname("xmasremote");
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  xTaskCreatePinnedToCore(netTask, "net", 8192, nullptr, 1, nullptr, 0);

  lastTouchMs = millis();
  redraw();
  enableLoopWDT();                       // reboot if the UI loop ever stalls
}

void loop() {
  // Take the newest state from the network task.
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  if (sharedVersion != seenVersion) {
    seenVersion = sharedVersion;
    ui = sharedState;
  }
  xSemaphoreGive(stateMutex);

  // Reconnect WiFi if the driver gave up.
  static uint32_t lastWifiCheck = 0;
  if (millis() - lastWifiCheck > 10000) {
    lastWifiCheck = millis();
    if (WiFi.status() != WL_CONNECTED) WiFi.reconnect();
  }

  startNetworkServices();
  if (mdnsReady) ArduinoOTA.handle();
  handleTouch();
  redraw();
  delay(15);
}
