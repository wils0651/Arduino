#include "TouchInput.h"
#include <SPI.h>
#include <XPT2046_Touchscreen.h>

// Touch lives on VSPI; the display is on HSPI (see User_Setup.h). Giving the
// touch controller its own SPIClass with its own pins is the whole point.
static SPIClass          touchSpi(VSPI);
static XPT2046_Touchscreen ts(PIN_TOUCH_CS, PIN_TOUCH_IRQ);

static Vec2 smoothed{0, 0};
static bool haveSmoothed = false;

void touchInit() {
  touchSpi.begin(PIN_TOUCH_CLK, PIN_TOUCH_MISO, PIN_TOUCH_MOSI, PIN_TOUCH_CS);
  ts.begin(touchSpi);
  ts.setRotation(TOUCH_ROTATION);       // independent of the display rotation
  haveSmoothed = false;
}

bool touchReadRaw(int16_t& x, int16_t& y, int16_t& z) {
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  x = p.x;
  y = p.y;
  z = p.z;
  return true;
}

bool touchRead(Vec2& outScreen, float& outZ) {
  int16_t rx, ry, rz;
  if (!touchReadRaw(rx, ry, rz) || rz < TOUCH_Z_THRESHOLD) {
    haveSmoothed = false;
    return false;
  }

  float sx = mapf(rx, TOUCH_RAW_MIN_X, TOUCH_RAW_MAX_X, 0.0f, (float)SCREEN_W);
  float sy = mapf(ry, TOUCH_RAW_MIN_Y, TOUCH_RAW_MAX_Y, 0.0f, (float)SCREEN_H);
  sx = constrain(sx, 0.0f, (float)(SCREEN_W - 1));
  sy = constrain(sy, 0.0f, (float)(SCREEN_H - 1));
  Vec2 raw{sx, sy};

  if (!haveSmoothed) {
    smoothed = raw;
    haveSmoothed = true;
  } else {
    smoothed.x += (raw.x - smoothed.x) * TOUCH_SMOOTH_ALPHA;
    smoothed.y += (raw.y - smoothed.y) * TOUCH_SMOOTH_ALPHA;
  }

  outScreen = smoothed;
  outZ = rz;
  return true;
}
