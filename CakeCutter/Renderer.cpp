#include "Renderer.h"
#include "Cake.h"
#include "Hair.h"
#include "Knife.h"
#include <TFT_eSPI.h>

static TFT_eSPI   tft;
static TFT_eSprite spr = TFT_eSprite(&tft);

bool renderInit() {
  pinMode(PIN_BACKLIGHT, OUTPUT);
  digitalWrite(PIN_BACKLIGHT, HIGH);          // screen is black until this is HIGH

  tft.init();
  tft.setRotation(SCREEN_ROTATION);
  tft.fillScreen(COLOR_BG);

  spr.setColorDepth(16);
  if (spr.createSprite(SCREEN_W, BAND_H) == nullptr) return false;
  return true;
}

// ---- band culling + dirty tracking ------------------------------------
//
// SPI bandwidth is the wall: a full 320x240x16 blit is ~30 ms at 40 MHz (the
// highest clean clock on this panel), so pushing both bands every frame caps us
// near 30 fps. drawScene() runs once per band; anything whose screen-y extent
// misses the band is skipped before any draw call. On top of that, a band with
// nothing in it is not pushed at all — unless it had something last frame, in
// which case it gets one final background push to clear it. At rest only the
// bottom band (plate + cake + hair) is live, so we push ~half a screen.

static int  g_bandTop = 0;
static int  g_bandBot = BAND_H;
static bool g_bandDrew = false;                 // set by any draw in the band
static bool g_bandWasDirty[NUM_BANDS] = {false};

static inline bool bandHas(float minY, float maxY) {
  if (maxY < (float)g_bandTop || minY >= (float)g_bandBot) return false;
  g_bandDrew = true;
  return true;
}

// ---- drawing helpers (world coords; the sprite is shifted by -g_bandTop) ---

static uint16_t blend565(uint16_t a, uint16_t b, float t) {
  int ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
  int br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
  int r = ar + (int)((br - ar) * t);
  int g = ag + (int)((bg - ag) * t);
  int bl = ab + (int)((bb - ab) * t);
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

// convex polygon as a triangle fan from p[0]
static void fillPoly(const Poly& poly, uint16_t color) {
  int yo = -g_bandTop;
  for (uint8_t i = 1; i + 1 < poly.n; i++) {
    spr.fillTriangle(
      (int)poly.p[0].x,     (int)poly.p[0].y + yo,
      (int)poly.p[i].x,     (int)poly.p[i].y + yo,
      (int)poly.p[i + 1].x, (int)poly.p[i + 1].y + yo,
      color);
  }
}

static void fillPolyCulled(const Poly& poly, uint16_t color) {
  Vec2 lo, hi;
  polyBounds(poly, lo, hi);
  if (!bandHas(lo.y, hi.y)) return;
  fillPoly(poly, color);
}

static void drawScene() {
  int yo = -g_bandTop;

  // plate (fixed screen position)
  if (bandHas(190.0f, 226.0f)) {
    spr.fillEllipse(160, 202 + yo, 104, 12, COLOR_PLATE);
    spr.fillRect(150, 204 + yo, 20, 20, COLOR_PLATE);
  }

  // cake pieces: sponge then frosting, both transformed with the piece
  Poly w;
  for (int i = 0; i < MAX_PIECES; i++) {
    const Piece& pc = g_pieces[i];
    if (!pc.active) continue;
    cakeWorldPoly(pc, pc.sponge, w);
    Vec2 lo, hi;
    polyBounds(w, lo, hi);
    if (!bandHas(lo.y, hi.y)) continue;
    fillPoly(w, COLOR_SPONGE);
    if (pc.frosting.n >= 3) {
      cakeWorldPoly(pc, pc.frosting, w);
      fillPoly(w, COLOR_FROSTING);
    }
  }

  // hair on top of the cake
  for (int i = 0; i < MAX_STRANDS; i++) {
    const Strand& s = g_strands[i];
    if (s.pieceIdx < 0) continue;
    float lo = s.p[0].y, hi = s.p[0].y;
    for (int k = 1; k < HAIR_SEGS; k++) {
      lo = min(lo, s.p[k].y);
      hi = max(hi, s.p[k].y);
    }
    if (!bandHas(lo, hi)) continue;
    for (int k = 0; k + 1 < HAIR_SEGS; k++) {
      int x0 = (int)s.p[k].x,     y0 = (int)s.p[k].y + yo;
      int x1 = (int)s.p[k + 1].x, y1 = (int)s.p[k + 1].y + yo;
      spr.drawLine(x0, y0, x1, y1, s.color);
      spr.drawLine(x0 + 1, y0, x1 + 1, y1, s.color);   // 1px doubling for weight
    }
  }

  // swipe trail behind the blade
  Vec2 trail[TRAIL_LEN];
  uint8_t tn = knifeTrail(trail, TRAIL_LEN);
  for (uint8_t i = 0; i + 1 < tn; i++) {
    if (!bandHas(min(trail[i].y, trail[i + 1].y), max(trail[i].y, trail[i + 1].y))) continue;
    float age = (float)i / TRAIL_LEN;                  // 0 = newest
    uint16_t c = blend565(COLOR_TRAIL, COLOR_BG, age);
    spr.drawLine((int)trail[i].x,     (int)trail[i].y + yo,
                 (int)trail[i + 1].x, (int)trail[i + 1].y + yo, c);
  }

  // knife
  Poly blade, handle;
  knifeBladePoly(blade);
  knifeHandlePoly(handle);
  fillPolyCulled(handle, COLOR_HANDLE);
  fillPolyCulled(blade,  COLOR_BLADE);
}

uint32_t g_tFill = 0, g_tDraw = 0, g_tPush = 0;   // per-frame phase timers (us)

void renderFrame() {
  g_tFill = g_tDraw = g_tPush = 0;
  for (int band = 0; band < NUM_BANDS; band++) {
    g_bandTop = band * BAND_H;
    g_bandBot = g_bandTop + BAND_H;
    g_bandDrew = false;

    uint32_t a = micros();
    spr.fillSprite(COLOR_BG);
    uint32_t b = micros();
    drawScene();
    uint32_t c = micros();

    if (g_bandDrew || g_bandWasDirty[band]) {
      spr.pushSprite(0, g_bandTop);
    }
    uint32_t d = micros();
    g_bandWasDirty[band] = g_bandDrew;

    g_tFill += b - a;
    g_tDraw += c - b;
    g_tPush += d - c;
  }
}
