#include "Cake.h"

Piece g_pieces[MAX_PIECES];

static float    cakeOriginalArea = 0.0f;
static bool     respawnPending   = false;
static bool     respawnEvent     = false;
static uint32_t respawnAtMsec    = 0;

// --- rigid-body transforms -------------------------------------------------
Vec2 pieceToWorld(const Piece& pc, Vec2 local) {
  return vadd(pc.pos, vrot(local, sinf(pc.rot), cosf(pc.rot)));
}
Vec2 worldToPiece(const Piece& pc, Vec2 world) {
  return vrot(vsub(world, pc.pos), sinf(-pc.rot), cosf(-pc.rot));
}
void cakeWorldPoly(const Piece& pc, const Poly& local, Poly& out) {
  float s = sinf(pc.rot), c = cosf(pc.rot);
  out.n = local.n;
  for (uint8_t i = 0; i < local.n; i++) out.p[i] = vadd(pc.pos, vrot(local.p[i], s, c));
}

// topmost boundary y of a piece's sponge at a given world x (for hair roots)
bool cakeSurfaceY(const Piece& pc, float wx, float& yTop) {
  Poly w;
  cakeWorldPoly(pc, pc.sponge, w);
  bool found = false;
  float best = 1e9f;
  for (uint8_t i = 0; i < w.n; i++) {
    Vec2 a = w.p[i], b = w.p[(i + 1) % w.n];
    if ((a.x <= wx) == (b.x <= wx)) continue;          // edge does not span wx
    if (fabsf(b.x - a.x) < 1e-4f) continue;
    float t = (wx - a.x) / (b.x - a.x);
    float y = a.y + (b.y - a.y) * t;
    if (y < best) { best = y; found = true; }
  }
  if (found) yTop = best;
  return found;
}

// --- construction --------------------------------------------------------

// Clip a piece's sponge by the horizontal frosting line (piece-local) and store
// the top strip as the frosting sub-poly. Correct for a resting cake (rot ~ 0);
// a tumbling re-cut piece gets a slightly-off frosting line, which is fine.
static void buildFrosting(Piece& pc) {
  Vec2 lo, hi;
  polyBounds(pc.sponge, lo, hi);
  float yLine = lo.y + FROSTING_H;
  Vec2 la{-1000.0f, yLine}, lb{1000.0f, yLine};   // la->lb points +x
  // side(la,lb,q) = 2000 * (q.y - yLine); keepSign -1 keeps q.y <= yLine (the top)
  if (!clipHalfPlane(pc.sponge, la, lb, -1.0f, pc.frosting)) pc.frosting.n = 0;
}

// Build a piece from a world-space polygon: re-centre on its centroid.
static void makePieceFromWorld(Piece& pc, const Poly& world, float rot) {
  Vec2 c = polyCentroid(world);
  pc.sponge.n = world.n;
  float s = sinf(-rot), co = cosf(-rot);
  for (uint8_t i = 0; i < world.n; i++) {
    pc.sponge.p[i] = vrot(vsub(world.p[i], c), s, co);   // back into local frame
  }
  pc.pos = c;
  pc.vel = Vec2{0, 0};
  pc.rot = rot;
  pc.angVel = 0.0f;
  pc.active = true;
  pc.resting = false;
  buildFrosting(pc);
}

static void spawnWholeCake() {
  for (int i = 0; i < MAX_PIECES; i++) g_pieces[i].active = false;

  // trapezoid with a domed (still convex) top, sitting on the plate
  Poly cake;
  cake.n = 7;
  cake.p[0] = Vec2{ 88.0f, 198.0f};   // bottom-left
  cake.p[1] = Vec2{232.0f, 198.0f};   // bottom-right
  cake.p[2] = Vec2{224.0f, 150.0f};   // right
  cake.p[3] = Vec2{200.0f, 130.0f};   // top-right shoulder
  cake.p[4] = Vec2{160.0f, 122.0f};   // dome apex
  cake.p[5] = Vec2{120.0f, 130.0f};   // top-left shoulder
  cake.p[6] = Vec2{ 96.0f, 150.0f};   // left

  makePieceFromWorld(g_pieces[0], cake, 0.0f);
  g_pieces[0].resting = true;
  cakeOriginalArea = polyArea(g_pieces[0].sponge);
}

void cakeInit() {
  respawnPending = false;
  respawnEvent   = false;
  spawnWholeCake();
}

// --- cutting -------------------------------------------------------------

static int8_t firstFreeSlot() {
  for (int8_t i = 0; i < MAX_PIECES; i++) if (!g_pieces[i].active) return i;
  return -1;
}

// piece radius = furthest local vertex from the centre (for offscreen test)
static float pieceRadius(const Piece& pc) {
  float r = 0.0f;
  for (uint8_t i = 0; i < pc.sponge.n; i++) r = max(r, vlen(pc.sponge.p[i]));
  return r;
}

CutResult cakeCut(Vec2 a, Vec2 b) {
  CutResult res{false, a, b, -1, -1};

  for (int8_t i = 0; i < MAX_PIECES; i++) {
    Piece& pc = g_pieces[i];
    if (!pc.active) continue;
#ifndef BOTH_HALVES_FLY
    if (!pc.resting) continue;              // only slice the cake on the plate
#endif

    Vec2 la = worldToPiece(pc, a);
    Vec2 lb = worldToPiece(pc, b);

    Poly h1, h2;
    if (!clipHalfPlane(pc.sponge, la, lb,  1.0f, h1)) continue;
    if (!clipHalfPlane(pc.sponge, la, lb, -1.0f, h2)) continue;

    float area1 = polyArea(h1);
    float area2 = polyArea(h2);
    if (area1 < MIN_PIECE_AREA || area2 < MIN_PIECE_AREA) continue;   // sliver: reject

    // local -> world polygons for the two halves
    Poly w1, w2;
    cakeWorldPoly(pc, h1, w1);
    cakeWorldPoly(pc, h2, w2);

    bool oneIsBigger = area1 >= area2;
    const Poly& bigW   = oneIsBigger ? w1 : w2;
    const Poly& smallW = oneIsBigger ? w2 : w1;

    float rot = pc.rot;
    int8_t slot = firstFreeSlot();

    // larger half keeps this slot, stays resting with a brief wobble
    Piece big;
    makePieceFromWorld(big, bigW, rot);
    big.resting = true;
    big.angVel  = randf(-WOBBLE_SPIN, WOBBLE_SPIN);

    Piece small;
    makePieceFromWorld(small, smallW, rot);

    // fling the smaller half: perpendicular to the blade, away from the big half
    Vec2 dir  = vnorm(vsub(b, a));
    Vec2 nrm  = vperp(dir);
    float sgn = vdot(vsub(polyCentroid(smallW), polyCentroid(bigW)), nrm) >= 0 ? 1.0f : -1.0f;
    small.vel = vscale(nrm, sgn * FLING_SPEED);
    small.vel.y -= FLING_POP;
    small.angVel = randf(-FLING_SPIN, FLING_SPIN);
#ifdef BOTH_HALVES_FLY
    big.resting = false;
    big.vel = vscale(nrm, -sgn * FLING_SPEED);
    big.vel.y -= FLING_POP;
    big.angVel = randf(-FLING_SPIN, FLING_SPIN);
#endif

    g_pieces[i] = big;
    res.landed = true;
    res.oldIdx = i;

    if (slot >= 0) {
      g_pieces[slot] = small;
      res.newIdx = slot;
    }
    return res;   // one cut per swipe
  }
  return res;
}

// --- per-frame update ----------------------------------------------------

void cakeUpdate(float dt, uint32_t nowMsec) {
  respawnEvent = false;

  for (int i = 0; i < MAX_PIECES; i++) {
    Piece& pc = g_pieces[i];
    if (!pc.active) continue;

    if (pc.resting) {
      // settle the wobble back to level
      pc.rot += pc.angVel * dt;
      pc.angVel *= 0.90f;
      pc.rot    *= 0.90f;
      if (fabsf(pc.angVel) < 0.05f) { pc.angVel = 0.0f; pc.rot = 0.0f; }
      continue;
    }

    pc.vel.y += GRAVITY * dt;
    pc.pos = vadd(pc.pos, vscale(pc.vel, dt));
    pc.rot += pc.angVel * dt;

    float r = pieceRadius(pc);
    if (pc.pos.y - r > SCREEN_H + 12 ||
        pc.pos.x + r < -12 ||
        pc.pos.x - r > SCREEN_W + 12) {
      pc.active = false;
    }
  }

  // whittle check: total resting area vs the original whole cake
  float restingArea = 0.0f;
  int   restingCount = 0;
  for (int i = 0; i < MAX_PIECES; i++) {
    if (g_pieces[i].active && g_pieces[i].resting) {
      restingArea += polyArea(g_pieces[i].sponge);
      restingCount++;
    }
  }

  if (!respawnPending && restingCount > 0 && cakeOriginalArea > 0.0f &&
      restingArea < CAKE_RESET_AREA_FRAC * cakeOriginalArea) {
    // topple whatever is left off the plate
    for (int i = 0; i < MAX_PIECES; i++) {
      Piece& pc = g_pieces[i];
      if (pc.active && pc.resting) {
        pc.resting = false;
        pc.vel = Vec2{randf(-30.0f, 30.0f), -20.0f};
        pc.angVel = randf(-3.0f, 3.0f);
      }
    }
    respawnPending = true;
    respawnAtMsec  = nowMsec + RESPAWN_DELAY_MSEC;
  }

  if (respawnPending && (int32_t)(nowMsec - respawnAtMsec) >= 0) {
    spawnWholeCake();
    respawnPending = false;
    respawnEvent   = true;
  }
}

bool cakeConsumeRespawnEvent() {
  bool e = respawnEvent;
  respawnEvent = false;
  return e;
}

uint8_t cakeActiveCount() {
  uint8_t n = 0;
  for (int i = 0; i < MAX_PIECES; i++) if (g_pieces[i].active) n++;
  return n;
}
