#include "Hair.h"

Strand g_strands[MAX_STRANDS];

// a little brown palette so strands aren't a flat block of one colour
static uint16_t hairShade(int i) {
  static const uint16_t shades[4] = {
    RGB565( 92,  56,  30),
    RGB565(110,  70,  38),
    RGB565( 74,  44,  24),
    RGB565(128,  84,  46),
  };
  return shades[i & 3];
}

void hairInit() {
  Piece& cake = g_pieces[0];
  Poly w;
  cakeWorldPoly(cake, cake.sponge, w);
  Vec2 lo, hi;
  polyBounds(w, lo, hi);

  for (int i = 0; i < MAX_STRANDS; i++) {
    Strand& s = g_strands[i];
    float t = (i + 0.5f) / MAX_STRANDS;
    float x = lo.x + (hi.x - lo.x) * t + randf(-3.0f, 3.0f);

    float ys;
    if (!cakeSurfaceY(cake, x, ys)) ys = lo.y;
    Vec2 rootW{x, ys - 1.0f};

    float lean = randf(-0.45f, 0.45f);
    s.pieceIdx  = 0;
    s.rootLocal = worldToPiece(cake, rootW);
    s.restDir   = Vec2{sinf(lean), -cosf(lean)};   // mostly up, slight lean
    s.rootWorld = rootW;
    s.color     = hairShade(i);

    for (int k = 0; k < HAIR_SEGS; k++) {
      s.p[k]    = vadd(rootW, vscale(s.restDir, HAIR_SEG_LEN * k));
      s.prev[k] = s.p[k];
    }
  }
}

void hairUpdate(float dt, Vec2 knifeTip, float knifeSpeed) {
  float dt2 = dt * dt;

  for (int i = 0; i < MAX_STRANDS; i++) {
    Strand& s = g_strands[i];
    if (s.pieceIdx < 0) continue;

    Piece& pc = g_pieces[s.pieceIdx];
    if (!pc.active) { s.pieceIdx = -1; continue; }

    float sr = sinf(pc.rot), cr = cosf(pc.rot);

    // 1. pin the root to the piece
    s.rootWorld = pieceToWorld(pc, s.rootLocal);
    s.p[0]      = s.rootWorld;
    s.prev[0]   = s.rootWorld;

    // 2. verlet integrate the free points under gravity
    for (int k = 1; k < HAIR_SEGS; k++) {
      Vec2 vel = vscale(vsub(s.p[k], s.prev[k]), HAIR_DAMPING);
      s.prev[k] = s.p[k];
      s.p[k].x += vel.x;
      s.p[k].y += vel.y + HAIR_GRAVITY * dt2;
    }

    // 3. length constraints (root stays pinned)
    for (int iter = 0; iter < HAIR_CONSTRAINT_ITERS; iter++) {
      for (int k = 1; k < HAIR_SEGS; k++) {
        Vec2 d = vsub(s.p[k], s.p[k - 1]);
        float L = vlen(d);
        if (L < 1e-4f) continue;
        float diff = (L - HAIR_SEG_LEN) / L;
        s.p[k] = vsub(s.p[k], vscale(d, diff));   // move only the outer point
      }
    }

    // 4. stiffness: pull each point toward its rest pose (this is what gives
    //    the hair body instead of limp noodles)
    for (int k = 1; k < HAIR_SEGS; k++) {
      Vec2 restLocalOff = vscale(s.restDir, HAIR_SEG_LEN * k);
      Vec2 restWorld = vadd(s.rootWorld, vrot(restLocalOff, sr, cr));
      s.p[k] = vadd(s.p[k], vscale(vsub(restWorld, s.p[k]), HAIR_STIFFNESS));
    }

    // 5. blade push: part the hair around the moving knife tip
    for (int k = 1; k < HAIR_SEGS; k++) {
      Vec2 d = vsub(s.p[k], knifeTip);
      float dist = vlen(d);
      if (dist < HAIR_PUSH_RADIUS && dist > 1e-3f) {
        float f = (1.0f - dist / HAIR_PUSH_RADIUS) * (0.6f + knifeSpeed * HAIR_PUSH_GAIN);
        if (f > HAIR_PUSH_MAX) f = HAIR_PUSH_MAX;
        s.p[k] = vadd(s.p[k], vscale(vscale(d, 1.0f / dist), f));
      }
    }
  }
}

// Cut shockwave: a velocity kick (via displacing prev) on every strand near the
// cut line, perpendicular to the blade, with a randomised component.
void hairOnCut(Vec2 a, Vec2 b) {
  float lineLen = vlen(vsub(b, a));
  if (lineLen < 1e-3f) return;
  Vec2 nrm = vperp(vnorm(vsub(b, a)));

  for (int i = 0; i < MAX_STRANDS; i++) {
    Strand& s = g_strands[i];
    if (s.pieceIdx < 0) continue;

    for (int k = 1; k < HAIR_SEGS; k++) {
      float signedDist = side(a, b, s.p[k]) / lineLen;
      float ad = fabsf(signedDist);
      if (ad >= CUT_SHOCK_RADIUS) continue;
      float scale = (1.0f - ad / CUT_SHOCK_RADIUS);
      float sgn = signedDist >= 0 ? 1.0f : -1.0f;
      Vec2 kick = vscale(nrm, sgn * CUT_SHOCK_IMPULSE * scale);
      kick.x += randf(-CUT_SHOCK_JITTER, CUT_SHOCK_JITTER);
      kick.y += randf(-CUT_SHOCK_JITTER, CUT_SHOCK_JITTER);
      s.prev[k] = vsub(s.prev[k], kick);      // prev pushed back => forward velocity
    }
  }
}

// After a piece splits, reassign every strand it owned to whichever half now
// holds its root. Strands on the flying half fly away with it; ties go to the
// larger half (which kept r.oldIdx).
void hairReroot(const CutResult& r) {
  if (!r.landed) return;

  for (int i = 0; i < MAX_STRANDS; i++) {
    Strand& s = g_strands[i];
    if (s.pieceIdx != r.oldIdx) continue;

    Vec2 rw = s.rootWorld;

    Poly bigW;
    cakeWorldPoly(g_pieces[r.oldIdx], g_pieces[r.oldIdx].sponge, bigW);
    bool inBig = pointInPoly(bigW, rw);

    bool inSmall = false;
    if (r.newIdx >= 0) {
      Poly smallW;
      cakeWorldPoly(g_pieces[r.newIdx], g_pieces[r.newIdx].sponge, smallW);
      inSmall = pointInPoly(smallW, rw);
    }

    int8_t target = r.oldIdx;                 // default / tie -> larger half
    if (inSmall && !inBig) {
      target = r.newIdx;
    } else if (!inBig && !inSmall) {
      // root ended up on the cut line / just outside: nearest centroid
      float dBig = vlen(vsub(rw, g_pieces[r.oldIdx].pos));
      if (r.newIdx >= 0) {
        float dSmall = vlen(vsub(rw, g_pieces[r.newIdx].pos));
        if (dSmall < dBig) target = r.newIdx;
      }
    }

    if (target < 0) { s.pieceIdx = -1; continue; }
    s.pieceIdx  = target;
    s.rootLocal = worldToPiece(g_pieces[target], rw);
  }
}
