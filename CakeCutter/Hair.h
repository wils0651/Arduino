// =============================================================================
//  Hair.h  —  sparse strands, verlet chains, blade push, cut shockwave
// =============================================================================
//
//  ~28 strands, each a HAIR_SEGS-point verlet chain with gravity, a stiffness
//  pull toward its rest pose, and length constraints. The root of every strand
//  is pinned to a point in some piece's local frame — so when a piece slides,
//  tumbles or falls, its hair is dragged along and the chain trails behind
//  automatically. That single pin is what makes the hair "move around".
//
//  On a cut: strands within CUT_SHOCK_RADIUS of the cut line get a velocity kick
//  (the whip), then each strand the split piece owned is re-rooted to whichever
//  half now contains its root.
// =============================================================================

#pragma once
#include "Geometry.h"
#include "Cake.h"

struct Strand {
  int8_t   pieceIdx;              // which piece owns the root; -1 = gone
  Vec2     rootLocal;             // root in that piece's local frame
  Vec2     restDir;               // unit rest direction, piece-local
  Vec2     rootWorld;             // cached each frame, used when re-rooting
  Vec2     p[HAIR_SEGS];
  Vec2     prev[HAIR_SEGS];
  uint16_t color;
};

extern Strand g_strands[MAX_STRANDS];

void hairInit();                                   // distribute roots on g_pieces[0]
void hairUpdate(float dt, Vec2 knifeTip, float knifeSpeed);
void hairOnCut(Vec2 a, Vec2 b);                    // shockwave
void hairReroot(const CutResult& r);               // reassign strands after a split
