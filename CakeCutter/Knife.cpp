#include "Knife.h"

static Vec2     g_tip{SCREEN_W * 0.5f, SCREEN_H * 0.5f};
static Vec2     g_vel{0, 0};
static float    g_angle = KNIFE_REST_ANGLE;
static bool     g_touched = false;
static bool     g_wasTouched = false;
static Vec2     g_strokePrevTip{0, 0};
static uint32_t g_lastCutMsec = 0;

static Vec2     g_trail[TRAIL_LEN];
static uint8_t  g_trailHead = 0;    // index of the newest sample
static uint8_t  g_trailCount = 0;

static float angleLerp(float a, float b, float t) {
  float d = b - a;
  while (d >  PI) d -= TWO_PI;
  while (d < -PI) d += TWO_PI;
  return a + d * t;
}

static void trailPush(Vec2 p) {
  g_trailHead = (g_trailHead + 1) % TRAIL_LEN;
  g_trail[g_trailHead] = p;
  if (g_trailCount < TRAIL_LEN) g_trailCount++;
}

void knifeUpdate(bool touched, Vec2 pt, float dt) {
  g_touched = touched;

  if (touched) {
    if (!g_wasTouched) {
      g_tip = pt;
      g_vel = Vec2{0, 0};
      g_strokePrevTip = pt;
      g_trailCount = 0;
    } else {
      Vec2 newTip = vadd(g_tip, vscale(vsub(pt, g_tip), KNIFE_POS_SMOOTH));
      Vec2 inst = dt > 1e-4f ? vscale(vsub(newTip, g_tip), 1.0f / dt) : Vec2{0, 0};
      g_vel = vadd(g_vel, vscale(vsub(inst, g_vel), KNIFE_VEL_SMOOTH));
      g_tip = newTip;
    }

    float sp = vlen(g_vel);
    if (sp > KNIFE_ANGLE_MIN_SPEED) {
      g_angle = angleLerp(g_angle, atan2f(g_vel.y, g_vel.x), KNIFE_ANGLE_SMOOTH);
    } else {
      g_angle = angleLerp(g_angle, KNIFE_REST_ANGLE, 0.05f);
    }
    trailPush(g_tip);
  } else {
    g_vel = Vec2{0, 0};
    g_angle = angleLerp(g_angle, KNIFE_REST_ANGLE, 0.08f);
    if (g_trailCount > 0) g_trailCount--;      // fade the trail out
  }

  g_wasTouched = touched;
}

bool knifeTryCut(Vec2& a, Vec2& b) {
  if (!g_touched) return false;
  if (vlen(g_vel) < CUT_MIN_SPEED) { g_strokePrevTip = g_tip; return false; }
  if ((uint32_t)(millis() - g_lastCutMsec) < CUT_COOLDOWN_MSEC) return false;

  a = g_strokePrevTip;
  b = g_tip;
  g_strokePrevTip = g_tip;
  return vlen(vsub(b, a)) > 1.5f;              // need a real segment to define a line
}

void knifeRegisterCut() { g_lastCutMsec = millis(); }

Vec2  knifeTip()     { return g_tip; }
float knifeSpeed()   { return vlen(g_vel); }
bool  knifeTouched() { return g_touched; }

static Vec2 kToWorld(Vec2 local) {
  return vadd(g_tip, vrot(local, sinf(g_angle), cosf(g_angle)));
}

void knifeBladePoly(Poly& out) {
  Vec2 L[4] = {
    { 0.0f,             0.0f},
    {-KNIFE_BLADE_LEN, -KNIFE_BLADE_W},
    {-KNIFE_BLADE_LEN - 6.0f, 0.0f},
    {-KNIFE_BLADE_LEN,  KNIFE_BLADE_W},
  };
  out.n = 4;
  for (int i = 0; i < 4; i++) out.p[i] = kToWorld(L[i]);
}

void knifeHandlePoly(Poly& out) {
  float x0 = -KNIFE_BLADE_LEN - 4.0f;
  float x1 = x0 - KNIFE_HANDLE_LEN;
  Vec2 L[4] = {
    {x0, -KNIFE_HANDLE_W},
    {x0,  KNIFE_HANDLE_W},
    {x1,  KNIFE_HANDLE_W},
    {x1, -KNIFE_HANDLE_W},
  };
  out.n = 4;
  for (int i = 0; i < 4; i++) out.p[i] = kToWorld(L[i]);
}

uint8_t knifeTrail(Vec2* buf, uint8_t maxN) {
  uint8_t n = min<uint8_t>(g_trailCount, maxN);
  for (uint8_t i = 0; i < n; i++) {
    int idx = (int)g_trailHead - i;
    while (idx < 0) idx += TRAIL_LEN;
    buf[i] = g_trail[idx];
  }
  return n;
}
