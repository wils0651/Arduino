// =============================================================================
//  CydSmokeTest  —  bring-up sketch for the ESP32-2432S028R "Cheap Yellow
//                   Display", to run BEFORE CakeCutter
// =============================================================================
//
//  Two modes, switched by CALIBRATE below.
//
//  CALIBRATE 0  (default):
//    Fills the screen red, then green, then blue, one second each, forever,
//    and prints raw touch (x, y, z) to Serial whenever the panel is pressed.
//    This one step resolves the three things that vary between CYD units:
//      - ILI9341 vs ST7789 controller  (garbage / shifted output => wrong driver)
//      - whether the panel needs inverted colour  (red fill shows cyan => invert)
//      - which rotation puts the origin where you expect
//    Change the driver / inversion in libraries/TFT_eSPI/User_Setup.h.
//
//  CALIBRATE 1:
//    Free-scribble calibration. Press and drag over the WHOLE panel — every edge
//    and all four corners — for ~15 seconds. Raw samples stream to Serial with a
//    running min/max printed once a second. When the extents stop growing, paste
//    them into CakeCutter/Config.h:
//      TOUCH_RAW_MIN_X / MAX_X / MIN_Y / MAX_Y
//    Resistive panels vary unit to unit — this is not optional. Cover all four
//    corners: mirrored / swapped touch axes are a classic CYD symptom and touch
//    rotation is independent of display rotation (fix via TOUCH_ROTATION).
//
//  Pin map here is duplicated from CakeCutter/Config.h on purpose so this sketch
//  stands alone. Display pins live in libraries/TFT_eSPI/User_Setup.h.
// =============================================================================

#include <SPI.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>

#define CALIBRATE 0

#define SCREEN_ROTATION 1
#define TOUCH_ROTATION  1

#define PIN_BACKLIGHT   21
#define PIN_TOUCH_CLK   25
#define PIN_TOUCH_MOSI  32
#define PIN_TOUCH_MISO  39
#define PIN_TOUCH_CS    33
#define PIN_TOUCH_IRQ   36

TFT_eSPI tft;
SPIClass touchSpi(VSPI);
XPT2046_Touchscreen ts(PIN_TOUCH_CS, PIN_TOUCH_IRQ);

// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("CydSmokeTest");
  Serial.printf("mode: %s\n", CALIBRATE ? "CALIBRATE" : "RGB + raw touch");

  pinMode(PIN_BACKLIGHT, OUTPUT);
  digitalWrite(PIN_BACKLIGHT, HIGH);        // screen stays black until this is HIGH

  tft.init();
  tft.setRotation(SCREEN_ROTATION);
  tft.fillScreen(TFT_BLACK);

  touchSpi.begin(PIN_TOUCH_CLK, PIN_TOUCH_MISO, PIN_TOUCH_MOSI, PIN_TOUCH_CS);
  ts.begin(touchSpi);
  ts.setRotation(TOUCH_ROTATION);

  Serial.printf("TFT %d x %d\n", tft.width(), tft.height());
}

#if CALIBRATE

// Free-scribble calibration. No aimed taps, no timing: press and drag the whole
// panel — every edge and all four corners — for ~15 seconds. Raw samples stream
// to Serial and a running min/max is printed once a second. When the min/max
// stops growing you have the extents; paste them into Config.h as
//   TOUCH_RAW_MIN_X = <minX>   TOUCH_RAW_MAX_X = <maxX>
//   TOUCH_RAW_MIN_Y = <minY>   TOUCH_RAW_MAX_Y = <maxY>
// Also note which physical edge drives minX vs maxX (and min/maxY): if dragging
// LEFT raises X, or dragging DOWN raises Y in an unexpected way, change
// TOUCH_ROTATION in Config.h until screen and finger agree.

void loop() {
  static int16_t minX = 4095, maxX = 0, minY = 4095, maxY = 0;
  static uint32_t nextReport = 0;
  static bool drawn = false;

  if (!drawn) {
    tft.fillScreen(TFT_NAVY);
    tft.setTextColor(TFT_WHITE, TFT_NAVY);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("SCRIBBLE EVERYWHERE", tft.width() / 2, tft.height() / 2 - 10, 2);
    tft.drawString("edges + corners, ~15s", tft.width() / 2, tft.height() / 2 + 12, 2);
    drawn = true;
  }

  if (ts.touched()) {
    TS_Point p = ts.getPoint();
    if (p.z >= 200) {
      if (p.x < minX) minX = p.x;
      if (p.x > maxX) maxX = p.x;
      if (p.y < minY) minY = p.y;
      if (p.y > maxY) maxY = p.y;
      Serial.printf("raw x=%4d y=%4d z=%4d\n", p.x, p.y, p.z);
    }
  }

  uint32_t now = millis();
  if (now >= nextReport) {
    Serial.printf(">> running extents  X:[%d..%d]  Y:[%d..%d]\n", minX, maxX, minY, maxY);
    nextReport = now + 1000;
  }
}

#else   // RGB + raw touch

void loop() {
  static const uint16_t cols[3] = {TFT_RED, TFT_GREEN, TFT_BLUE};
  static const char*    names[3] = {"RED", "GREEN", "BLUE"};
  static int i = 0;
  static uint32_t nextSwap = 0;
  static uint32_t nextIdle = 0;

  uint32_t now = millis();
  if (now >= nextSwap) {
    tft.fillScreen(cols[i]);
    Serial.printf("fill %s  (if this looks wrong: wrong driver, or needs invertDisplay)\n", names[i]);
    i = (i + 1) % 3;
    nextSwap = now + 1000;
  }

  if (ts.touched()) {
    TS_Point p = ts.getPoint();
    Serial.printf("TOUCH raw x=%d y=%d z=%d\n", p.x, p.y, p.z);
    delay(40);
  } else if (now >= nextIdle) {
    // Heartbeat: an unpressed raw sample, so the bus can be checked without a
    // finger on the panel. A live XPT2046 idles around z=0; all-0 or all-4095
    // on every axis usually means the touch SPI bus is dead / mis-pinned.
    TS_Point p = ts.getPoint();
    Serial.printf("idle  touched=%d  raw x=%d y=%d z=%d\n", ts.touched(), p.x, p.y, p.z);
    nextIdle = now + 3000;
  }
}

#endif
