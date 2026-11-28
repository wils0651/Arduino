// =============================================================================
//  Geometry.h  —  Vec2, fixed-capacity convex Poly, half-plane clip
// =============================================================================
//
//  The whole cut mechanic rests on one classic algorithm: splitting a convex
//  polygon with a line (Sutherland-Hodgman half-plane clipping, run once per
//  side). A convex polygon cut by a line always yields two convex polygons, so
//  the cake can be cut repeatedly with no special cases.
//
//  Everything here is fixed-size arrays and free functions — no malloc, no
//  classes. Important for a long-running sketch on an MCU.
// =============================================================================

#pragma once
#include <Arduino.h>
#include "Config.h"

struct Vec2 {
  float x, y;
};

inline Vec2  vadd(Vec2 a, Vec2 b)      { return Vec2{a.x + b.x, a.y + b.y}; }
inline Vec2  vsub(Vec2 a, Vec2 b)      { return Vec2{a.x - b.x, a.y - b.y}; }
inline Vec2  vscale(Vec2 a, float s)   { return Vec2{a.x * s, a.y * s}; }
inline float vdot(Vec2 a, Vec2 b)      { return a.x * b.x + a.y * b.y; }
inline float vlen(Vec2 a)              { return sqrtf(a.x * a.x + a.y * a.y); }
inline Vec2  vperp(Vec2 a)             { return Vec2{-a.y, a.x}; }
// rotate by an angle given as its sin/cos (caller computes once)
inline Vec2  vrot(Vec2 a, float s, float c) { return Vec2{a.x * c - a.y * s, a.x * s + a.y * c}; }
inline Vec2  vnorm(Vec2 a) { float l = vlen(a); return l > 1e-5f ? vscale(a, 1.0f / l) : Vec2{0, 0}; }

inline float mapf(float v, float a, float b, float c, float d) {
  return c + (v - a) * (d - c) / (b - a);
}
inline float randf(float lo, float hi) {
  return lo + (hi - lo) * (random(0, 10001) / 10000.0f);
}

struct Poly {
  Vec2 p[MAX_POLY_PTS];
  uint8_t n;
};

// cross product sign of (b-a) x (q-a): >0 => q is left of the a->b line
float side(Vec2 a, Vec2 b, Vec2 q);

// Clip `in` to the half-plane where side(a,b,p) * keepSign >= 0.
// Returns false if the result would overflow MAX_POLY_PTS or is degenerate
// (fewer than 3 points) — the caller then treats the cut as not landing.
bool clipHalfPlane(const Poly& in, Vec2 a, Vec2 b, float keepSign, Poly& out);

float polyArea(const Poly& poly);
Vec2  polyCentroid(const Poly& poly);
bool  pointInPoly(const Poly& poly, Vec2 q);
void  polyBounds(const Poly& poly, Vec2& lo, Vec2& hi);
