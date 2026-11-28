#include "Geometry.h"

float side(Vec2 a, Vec2 b, Vec2 q) {
  return (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x);
}

bool clipHalfPlane(const Poly& in, Vec2 a, Vec2 b, float keepSign, Poly& out) {
  out.n = 0;
  if (in.n < 3) return false;

  for (uint8_t i = 0; i < in.n; i++) {
    Vec2 cur = in.p[i];
    Vec2 nxt = in.p[(i + 1) % in.n];
    float dc = side(a, b, cur) * keepSign;
    float dn = side(a, b, nxt) * keepSign;
    bool curIn = dc >= 0.0f;
    bool nxtIn = dn >= 0.0f;

    if (curIn) {
      if (out.n >= MAX_POLY_PTS) return false;
      out.p[out.n++] = cur;
    }
    if (curIn != nxtIn) {
      // dc and dn have opposite signs, so (dc - dn) is safely non-zero
      float t = dc / (dc - dn);
      Vec2 hit = vadd(cur, vscale(vsub(nxt, cur), t));
      if (out.n >= MAX_POLY_PTS) return false;
      out.p[out.n++] = hit;
    }
  }
  return out.n >= 3;
}

float polyArea(const Poly& poly) {
  if (poly.n < 3) return 0.0f;
  float a = 0.0f;
  for (uint8_t i = 0; i < poly.n; i++) {
    Vec2 p0 = poly.p[i];
    Vec2 p1 = poly.p[(i + 1) % poly.n];
    a += p0.x * p1.y - p1.x * p0.y;
  }
  return fabsf(a) * 0.5f;
}

Vec2 polyCentroid(const Poly& poly) {
  float a = 0.0f, cx = 0.0f, cy = 0.0f;
  for (uint8_t i = 0; i < poly.n; i++) {
    Vec2 p0 = poly.p[i];
    Vec2 p1 = poly.p[(i + 1) % poly.n];
    float cross = p0.x * p1.y - p1.x * p0.y;
    a  += cross;
    cx += (p0.x + p1.x) * cross;
    cy += (p0.y + p1.y) * cross;
  }
  if (fabsf(a) < 1e-4f) {                 // degenerate: average the vertices
    Vec2 s{0, 0};
    for (uint8_t i = 0; i < poly.n; i++) s = vadd(s, poly.p[i]);
    return poly.n ? vscale(s, 1.0f / poly.n) : Vec2{0, 0};
  }
  a *= 0.5f;
  return Vec2{cx / (6.0f * a), cy / (6.0f * a)};
}

bool pointInPoly(const Poly& poly, Vec2 q) {
  bool inside = false;
  for (uint8_t i = 0, j = poly.n - 1; i < poly.n; j = i++) {
    Vec2 a = poly.p[i], b = poly.p[j];
    if (((a.y > q.y) != (b.y > q.y)) &&
        (q.x < (b.x - a.x) * (q.y - a.y) / (b.y - a.y) + a.x)) {
      inside = !inside;
    }
  }
  return inside;
}

void polyBounds(const Poly& poly, Vec2& lo, Vec2& hi) {
  lo = Vec2{ 1e9f,  1e9f};
  hi = Vec2{-1e9f, -1e9f};
  for (uint8_t i = 0; i < poly.n; i++) {
    lo.x = min(lo.x, poly.p[i].x);
    lo.y = min(lo.y, poly.p[i].y);
    hi.x = max(hi.x, poly.p[i].x);
    hi.y = max(hi.y, poly.p[i].y);
  }
}
