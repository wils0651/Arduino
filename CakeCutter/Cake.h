// =============================================================================
//  Cake.h  —  Piece (sponge + frosting sub-polys, rigid body), cut(), respawn
// =============================================================================
//
//  Model the cake as a trapezoid with a slightly domed (still convex) top. A
//  cut clips the piece both ways in piece-local space; if both halves clear
//  MIN_PIECE_AREA the piece is replaced by two new ones, each re-centred on its
//  own centroid. The SMALLER half is flung with gravity + spin; the LARGER stays
//  on the plate with a brief wobble — so you whittle the cake down slice by
//  slice. Once the remainder drops below CAKE_RESET_AREA_FRAC of the original
//  area it topples off too and, after a short delay, a fresh cake respawns.
// =============================================================================

#pragma once
#include "Geometry.h"

struct Piece {
  Poly  sponge;      // full outline, piece-local coords (centred on centroid)
  Poly  frosting;    // top strip of the same outline, piece-local
  Vec2  pos, vel;    // world
  float rot, angVel;
  bool  active;
  bool  resting;     // on the plate (no gravity) vs airborne
};

// What a cut did, so hair can re-root and the LED can pulse.
struct CutResult {
  bool   landed;
  Vec2   a, b;       // world-space cut line (extend to infinite line to use)
  int8_t oldIdx;     // slot that kept the LARGER half
  int8_t newIdx;     // slot that got the flung SMALLER half; -1 if none free
};

extern Piece g_pieces[MAX_PIECES];

void      cakeInit();
CutResult cakeCut(Vec2 a, Vec2 b);
void      cakeUpdate(float dt, uint32_t nowMsec);
bool      cakeConsumeRespawnEvent();   // true once, on the frame a cake respawns
uint8_t   cakeActiveCount();

// helpers shared with Hair / Renderer
Vec2 pieceToWorld(const Piece& pc, Vec2 local);
Vec2 worldToPiece(const Piece& pc, Vec2 world);
void cakeWorldPoly(const Piece& pc, const Poly& local, Poly& out);
bool cakeSurfaceY(const Piece& pc, float worldX, float& yTop);  // topmost boundary y
