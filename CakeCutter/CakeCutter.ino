// =============================================================================
//  CakeCutter  —  ESP32-2432S028R "Cheap Yellow Display"
// =============================================================================
//
//  There is a cake and a knife. You can cut the cake with the knife. The cake
//  has hair. When you cut the cake the hair moves around.
//
//  Boots to a hairy cake on a plate, draws a knife that tracks your finger, and
//  lets you slice the cake apart slice by slice with hair physics. On a landed
//  cut the onboard RGB LED pulses — during bring-up that is how you tell "cut
//  detection didn't fire" apart from "cut fired but rendered wrong".
//
//  Split across files because the geometry, physics and rendering concerns are
//  genuinely separable (see WIRING.md). Still house style otherwise: plain
//  structs + free functions, no classes, no dynamic allocation, every tunable
//  in Config.h, generous Serial tracing.
//
//  BEFORE this sketch will do anything useful: run CydSmokeTest first to confirm
//  the pin map / controller variant / colour inversion / rotation, then its
//  CALIBRATE pass to fill in the TOUCH_RAW_* constants in Config.h.
// =============================================================================

#include "Config.h"
#include "Geometry.h"
#include "Cake.h"
#include "Hair.h"
#include "Knife.h"
#include "TouchInput.h"
#include "Renderer.h"

static uint32_t lastMsec       = 0;
static float    accumMsec      = 0.0f;
static uint32_t ledFlashUntil  = 0;
static uint32_t fpsWindowMsec  = 0;
static uint16_t framesThisWindow = 0;
static uint32_t renderUsecAccum = 0;

// ---- onboard RGB LED (active LOW) ---------------------------------------
static void ledWrite(bool r, bool g, bool b) {
  digitalWrite(PIN_LED_R, r ? LOW : HIGH);
  digitalWrite(PIN_LED_G, g ? LOW : HIGH);
  digitalWrite(PIN_LED_B, b ? LOW : HIGH);
}
static void ledOff()   { ledWrite(false, false, false); }
static void ledPulse() { ledWrite(false, false, true); }   // blue blip on a cut

static void haltBlink(const char* why) {
  Serial.print("FATAL: ");
  Serial.println(why);
  for (;;) {
    ledWrite(true, false, false);
    delay(200);
    ledOff();
    delay(200);
  }
}

// ---- one fixed-timestep physics step ----------------------------------
static void simStep(float dt, uint32_t now) {
  Vec2 touchPt;
  float touchZ;
  bool touched = touchRead(touchPt, touchZ);

  knifeUpdate(touched, touched ? touchPt : knifeTip(), dt);

  Vec2 a, b;
  if (knifeTryCut(a, b)) {
    CutResult r = cakeCut(a, b);
    if (r.landed) {
      hairReroot(r);
      hairOnCut(r.a, r.b);
      knifeRegisterCut();
      ledPulse();
      ledFlashUntil = now + LED_FLASH_MSEC;
      Serial.printf("cut  a(%.0f,%.0f) b(%.0f,%.0f)  pieces=%u\n",
                    a.x, a.y, b.x, b.y, cakeActiveCount());
    }
  }

  cakeUpdate(dt, now);
  if (cakeConsumeRespawnEvent()) {
    hairInit();
    Serial.println("cake respawned");
  }

  hairUpdate(dt, knifeTip(), knifeSpeed());
}

// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("CakeCutter  —  CYD ESP32-2432S028R  2026.09.07");

  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  ledOff();

  randomSeed(esp_random());   // hair jitter / fling spin differ each boot

  Serial.printf("largest free block before sprite: %u\n", (unsigned)ESP.getMaxAllocHeap());
  if (!renderInit()) haltBlink("band sprite allocation failed");
  Serial.printf("free heap after createSprite(): %u  (largest block %u)\n",
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());

  touchInit();
  cakeInit();
  hairInit();
  Serial.printf("free heap after world init:     %u\n", (unsigned)ESP.getFreeHeap());

  uint32_t now = millis();
  lastMsec = now;
  fpsWindowMsec = now;
}

void loop() {
  uint32_t now = millis();
  float frameMsec = (float)(now - lastMsec);
  lastMsec = now;
  if (frameMsec > 100.0f) frameMsec = 100.0f;     // clamp after a stall
  accumMsec += frameMsec;

  const float stepMsec = 1000.0f / TARGET_FPS;
  const float dt = stepMsec / 1000.0f;

  uint8_t steps = 0;
  while (accumMsec >= stepMsec && steps < MAX_STEPS_PER_FRAME) {
    accumMsec -= stepMsec;
    steps++;
    simStep(dt, now);
  }

  uint32_t renderStart = micros();
  renderFrame();
  renderUsecAccum += micros() - renderStart;
  framesThisWindow++;

  if (now >= ledFlashUntil && ledFlashUntil != 0) {
    ledOff();
    ledFlashUntil = 0;
  }

  if (now - fpsWindowMsec >= 1000) {
    extern uint32_t g_tFill, g_tDraw, g_tPush;
    Serial.printf("fps=%u  render=%uus (fill %u draw %u push %u)  heap=%u  pieces=%u\n",
                  framesThisWindow,
                  (unsigned)(framesThisWindow ? renderUsecAccum / framesThisWindow : 0),
                  (unsigned)g_tFill, (unsigned)g_tDraw, (unsigned)g_tPush,
                  (unsigned)ESP.getFreeHeap(), cakeActiveCount());
    framesThisWindow = 0;
    renderUsecAccum = 0;
    fpsWindowMsec = now;
  }
}
