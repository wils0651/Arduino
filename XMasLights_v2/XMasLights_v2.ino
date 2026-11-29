// XMasLights_v2 — ESP32 Christmas light controller (WS2811 string, 100 LEDs, GPIO 19)
//
// Rewrite of XMasLights_v1, which froze after running for a while. The causes fixed here:
//   * v1 changed the LED buffer and wrote SPIFFS from ESPAsyncWebServer callbacks, which run in
//     a different FreeRTOS task than loop(), so two tasks raced on `leds` and on the filesystem.
//   * v1 pushed pixels from a hand-rolled "show task" on core 0 (the WiFi core) with a 200 ms
//     notify timeout; when a show overran, `userTaskHandle` was already 0 and the show task
//     called xTaskNotifyGive(NULL), crashing or wedging the scheduler.
//   * v1 never reconnected WiFi after the initial connect, so a router blip made it look dead.
//   * v1 rewrote a flash file every 10 minutes and on every button press; flash writes stall
//     both cores, and a write interrupted by a power cut could corrupt SPIFFS.
//
// This version does everything in loop() on one task: the synchronous WebServer is polled with
// handleClient(), FastLED.show() is called directly, state lives in NVS (Preferences, wear
// levelled and power-fail safe) and is written only when it changes, WiFi reconnects on its own
// and the lights keep running without it, and the loop watchdog reboots the board if anything
// ever does hang for more than a few seconds.
//
// The web page is built into the sketch, so there is no data/ folder to upload.
// Open http://xmaslights.local/ (or the IP printed on the serial monitor at 115200 baud).

#include <FastLED.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>

// ---- Hardware (from v1) ----
#define DATA_PIN    19
#define LED_TYPE    WS2811
#define COLOR_ORDER GRB
#define NUM_LEDS    100
#define BRIGHTNESS  60
#define FRAMES_PER_SECOND 60
const int STATUS_LED_PIN = 2;   // on-board LED: lit while WiFi is down

// ---- Network ----
// WIFI_SSID and WIFI_PASSWORD live in wifi_credentials.h (same folder) so the network is easy to change.
#include "wifi_credentials.h"
const char* HOSTNAME      = "xmaslights";

// ---- Behaviour ----
const uint32_t AUTO_OFF_MS          = 5UL * 60 * 60 * 1000;  // lights turn off after 5 hours on
const uint32_t SAVE_ELAPSED_EVERY_MS = 10UL * 60 * 1000;     // persist on-time every 10 min
const uint32_t SAVE_DEBOUNCE_MS     = 3000;                  // batch rapid button presses
const uint32_t WIFI_CHECK_MS        = 10000;
const uint32_t WIFI_RESTART_AFTER_MS = 30UL * 60 * 1000;     // reboot if WiFi is gone this long

CRGB leds[NUM_LEDS];
WebServer server(80);
Preferences prefs;

// ---- Patterns ----
void rainbow();
void rainbowWithGlitter();
void confetti();
void sinelon();
void juggle();
void bpm();
void redGreen();

struct Pattern { const char* name; void (*fn)(); };
const Pattern PATTERNS[] = {
  { "Rainbow",          rainbow },
  { "Rainbow + glitter", rainbowWithGlitter },
  { "Confetti",         confetti },
  { "Sinelon",          sinelon },
  { "Juggle",           juggle },
  { "BPM",              bpm },
  { "Red / green",      redGreen },
};
const uint8_t NUM_PATTERNS = sizeof(PATTERNS) / sizeof(PATTERNS[0]);

// ---- State ----
bool     ledsOn = false;
uint8_t  patternIndex = 0;
uint8_t  gHue = 0;
uint32_t onSinceMs = 0;          // millis() when the current on-period started (adjusted for saved time)
bool     saveDirty = false;
uint32_t saveRequestedMs = 0;
uint32_t lastElapsedSaveMs = 0;
uint32_t wifiLostSinceMs = 0;
bool     mdnsStarted = false;

uint32_t elapsedOnMs() { return ledsOn ? millis() - onSinceMs : 0; }

void requestSave() {
  saveDirty = true;
  saveRequestedMs = millis();
}

void saveState() {
  prefs.putBool("on", ledsOn);
  prefs.putUChar("pattern", patternIndex);
  prefs.putULong("elapsed", elapsedOnMs());
  saveDirty = false;
  lastElapsedSaveMs = millis();
  Serial.printf("Saved: on=%d pattern=%u elapsed=%lus\n", ledsOn, patternIndex,
                (unsigned long)(elapsedOnMs() / 1000));
}

void loadState() {
  ledsOn = prefs.getBool("on", false);
  patternIndex = prefs.getUChar("pattern", 0);
  if (patternIndex >= NUM_PATTERNS) patternIndex = 0;
  uint32_t elapsed = prefs.getULong("elapsed", 0);
  if (elapsed >= AUTO_OFF_MS) ledsOn = false;   // was already due to turn off
  onSinceMs = millis() - (ledsOn ? elapsed : 0);
  Serial.printf("Loaded: on=%d pattern=%u elapsed=%lus\n", ledsOn, patternIndex,
                (unsigned long)(elapsed / 1000));
}

void setOn(bool on) {
  if (on) onSinceMs = millis();   // pressing ON (again) restarts the auto-off timer
  ledsOn = on;
  if (!on) FastLED.clear();
  requestSave();
}

void stepPattern(int delta) {
  patternIndex = (patternIndex + NUM_PATTERNS + delta) % NUM_PATTERNS;
  FastLED.clear();             // patterns that fade start from black
  if (ledsOn) onSinceMs = millis();
  requestSave();
}

// ---- Web ----
const char PAGE_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html>
<html><head><title>X-Mas Lights</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<link rel="icon" href="data:,">
<style>
html{font-family:Helvetica,Arial,sans-serif;text-align:center}
h1{color:#0F3376;padding:2vh}
p{font-size:1.5rem}
.button{display:inline-block;background:#008CBA;border:none;border-radius:4px;color:#fff;
padding:16px 40px;text-decoration:none;font-size:30px;margin:2px;cursor:pointer}
.secondary{background:darkblue;padding:10px 20px;font-size:20px}
small{color:#666}
</style></head><body>
<h1>Rock Pile Christmas Lights</h1>
)HTML";

const char PAGE_TAIL[] PROGMEM = R"HTML(
<p><a class="button" href="/on">ON</a></p>
<p><a class="button" href="/off">OFF</a></p>
<p><a class="button" href="/next">NEXT</a></p>
<p><a class="button" href="/prev">PREVIOUS</a></p>
<p><a class="button secondary" href="/">status</a></p>
</body></html>
)HTML";

void handleRoot() {
  String body;
  body.reserve(1800);
  body += FPSTR(PAGE_HEAD);
  body += "<p>Current state: <strong>";
  body += ledsOn ? PATTERNS[patternIndex].name : "off";
  body += "</strong></p>";
  if (ledsOn) {
    uint32_t remainingMin = (AUTO_OFF_MS - elapsedOnMs()) / 60000;
    body += "<p><small>Auto-off in ";
    body += String(remainingMin / 60) + " h " + String(remainingMin % 60) + " min</small></p>";
  } else {
    body += "<p><small>Next pattern: ";
    body += PATTERNS[patternIndex].name;
    body += "</small></p>";
  }
  body += FPSTR(PAGE_TAIL);
  server.send(200, "text/html", body);
}

// Redirect back to "/" after an action so refreshing the page doesn't repeat it.
void redirectHome() {
  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "");
}

void handleStatus() {
  String json = "{\"on\":";
  json += ledsOn ? "true" : "false";
  json += ",\"pattern\":\"";
  json += PATTERNS[patternIndex].name;
  json += "\",\"autoOffSeconds\":";
  json += ledsOn ? String((AUTO_OFF_MS - elapsedOnMs()) / 1000) : String(0);
  json += ",\"uptimeSeconds\":";
  json += String(millis() / 1000);
  json += ",\"freeHeap\":";
  json += String(ESP.getFreeHeap());
  json += ",\"rssi\":";
  json += String(WiFi.RSSI());
  json += "}";
  server.send(200, "application/json", json);
}

void setupWeb() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/on", HTTP_GET, [] { setOn(true); redirectHome(); });
  server.on("/off", HTTP_GET, [] { setOn(false); redirectHome(); });
  server.on("/next", HTTP_GET, [] { stepPattern(1); redirectHome(); });
  server.on("/prev", HTTP_GET, [] { stepPattern(-1); redirectHome(); });
  server.on("/status", HTTP_GET, handleStatus);
  server.onNotFound([] { server.send(404, "text/plain", "Not found"); });
  server.begin();
}

// ---- WiFi ----
void onWiFiEvent(WiFiEvent_t event) {
  // Runs in the WiFi event task: only log here, never touch LEDs or flash.
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      Serial.print("WiFi connected, IP ");
      Serial.println(WiFi.localIP());
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      Serial.println("WiFi disconnected");
      break;
    default:
      break;
  }
}

void setupWiFi() {
  WiFi.onEvent(onWiFiEvent);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.setSleep(false);          // modem sleep causes dropped/slow HTTP requests
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);   // non-blocking: lights start right away
}

void maintainWiFi() {
  static uint32_t lastCheck = 0;
  uint32_t now = millis();
  if (now - lastCheck < WIFI_CHECK_MS) return;
  lastCheck = now;

  bool up = WiFi.status() == WL_CONNECTED;
  digitalWrite(STATUS_LED_PIN, up ? LOW : HIGH);

  if (up) {
    wifiLostSinceMs = 0;
    if (!mdnsStarted && MDNS.begin(HOSTNAME)) {
      MDNS.addService("http", "tcp", 80);
      mdnsStarted = true;
      Serial.printf("mDNS: http://%s.local/\n", HOSTNAME);
    }
    return;
  }

  if (wifiLostSinceMs == 0) wifiLostSinceMs = now;
  // Auto-reconnect normally handles this; nudge it in case the driver gave up.
  WiFi.reconnect();
  if (now - wifiLostSinceMs > WIFI_RESTART_AFTER_MS) {
    Serial.println("WiFi down too long, restarting");
    if (saveDirty) saveState();
    ESP.restart();
  }
}

// ---- Serial diagnostics ----
// Every 30 s print a health line. The DNS lookup is a real round trip through the router, so it
// shows whether the radio actually passes traffic even when WiFi.status() says "connected".
void printHealth() {
  bool up = WiFi.status() == WL_CONNECTED;
  String net = "down";
  if (up) {
    IPAddress resolved;
    uint32_t t0 = millis();
    bool ok = WiFi.hostByName("pool.ntp.org", resolved) == 1;
    net = ok ? "dns ok " + String(millis() - t0) + " ms" : "DNS FAILED";
  }
  Serial.printf("[%lus] wifi=%s rssi=%d ch=%d ip=%s %s | lights=%s pattern=%s heap=%u\n",
                (unsigned long)(millis() / 1000), up ? "up" : "DOWN", up ? WiFi.RSSI() : 0,
                WiFi.channel(), WiFi.localIP().toString().c_str(), net.c_str(),
                ledsOn ? "on" : "off", PATTERNS[patternIndex].name, ESP.getFreeHeap());
}

// Commands typed into the serial monitor (newline-terminated): on, off, next, prev, status.
void handleSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') {
      if (line.length() < 32) line += c;
      continue;
    }
    line.trim();
    if (line == "on") setOn(true);
    else if (line == "off") setOn(false);
    else if (line == "next") stepPattern(1);
    else if (line == "prev") stepPattern(-1);
    if (line.length()) printHealth();
    line = "";
  }
}

// ---- Arduino ----
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nStarting Christmas Light Controller v2");
  Serial.printf("Reset reason: %d\n", (int)esp_reset_reason());

  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, HIGH);

  FastLED.addLeds<LED_TYPE, DATA_PIN, COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);
  FastLED.setBrightness(BRIGHTNESS);
  FastLED.clear(true);

  prefs.begin("xmas", false);
  loadState();

  setupWiFi();
  setupWeb();

  enableLoopWDT();   // reboot if loop() ever stalls (default 5 s); fed after every loop()
}

void loop() {
  server.handleClient();
  maintainWiFi();
  handleSerial();
  EVERY_N_SECONDS(30) { printHealth(); }

  uint32_t now = millis();

  if (ledsOn && elapsedOnMs() >= AUTO_OFF_MS) {
    Serial.println("Auto-off timer reached");
    setOn(false);
  }

  if (saveDirty && now - saveRequestedMs >= SAVE_DEBOUNCE_MS) saveState();
  // millis(), not `now`: a saveState() just above moves lastElapsedSaveMs past `now`, and the
  // unsigned subtraction would wrap and trigger a second, immediate save.
  if (ledsOn && millis() - lastElapsedSaveMs >= SAVE_ELAPSED_EVERY_MS) saveState();

  static uint32_t lastFrame = 0;
  if (now - lastFrame >= 1000 / FRAMES_PER_SECOND) {
    lastFrame = now;
    if (ledsOn) {
      PATTERNS[patternIndex].fn();
    } else {
      FastLED.clear();
    }
    FastLED.show();
  }

  EVERY_N_MILLISECONDS(20) { gHue++; }

  delay(1);   // yield to the idle task / WiFi stack
}

// ---- Pattern implementations (from the FastLED DemoReel100 example, as in v1) ----
void addGlitter(fract8 chanceOfGlitter) {
  if (random8() < chanceOfGlitter) leds[random16(NUM_LEDS)] += CRGB::White;
}

void rainbow() { fill_rainbow(leds, NUM_LEDS, gHue, 7); }

void rainbowWithGlitter() {
  rainbow();
  addGlitter(80);
}

void confetti() {
  fadeToBlackBy(leds, NUM_LEDS, 10);
  leds[random16(NUM_LEDS)] += CHSV(gHue + random8(64), 200, 255);
}

void sinelon() {
  fadeToBlackBy(leds, NUM_LEDS, 20);
  leds[beatsin16(13, 0, NUM_LEDS - 1)] += CHSV(gHue, 255, 192);
}

void bpm() {
  const uint8_t beatsPerMinute = 62;
  CRGBPalette16 palette = PartyColors_p;
  uint8_t beat = beatsin8(beatsPerMinute, 64, 255);
  for (int i = 0; i < NUM_LEDS; i++) {
    leds[i] = ColorFromPalette(palette, gHue + (i * 2), beat - gHue + (i * 10));
  }
}

void juggle() {
  fadeToBlackBy(leds, NUM_LEDS, 20);
  uint8_t dothue = 0;
  for (int i = 0; i < 8; i++) {
    leds[beatsin16(i + 7, 0, NUM_LEDS - 1)] |= CHSV(dothue, 200, 255);
    dothue += 32;
  }
}

// Red, green and white chasing one step per second.
void redGreen() {
  uint8_t step = seconds16() % 3;
  for (int i = 0; i < NUM_LEDS; i++) {
    uint8_t k = (i + step) % 3;
    leds[i] = k == 0 ? CRGB::Green : (k == 1 ? CRGB::Red : CRGB::White);
  }
}
