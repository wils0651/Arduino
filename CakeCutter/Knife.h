// =============================================================================
//  Knife.h  —  blade/handle polygon, pose from touch, swipe trail, cut trigger
// =============================================================================
//
//  Blade quad + handle rect as a local-coordinate shape with the TIP AT THE
//  ORIGIN and the body extending along -x. The tip sits on the touch point and
//  the handle rides up-and-right, so your finger covers the handle, not the
//  blade. Angle follows a smoothed drag direction, easing back to a resting
//  angle when the finger is slow or still.
//
//  Cut trigger: while touched, once tip speed exceeds CUT_MIN_SPEED (and the
//  cooldown has elapsed) the segment from the previous tip to the current tip
//  is offered as a candidate cut. The caller extends it to a full line, tries
//  the cut, and calls knifeRegisterCut() only if it landed.
// =============================================================================

#pragma once
#include "Geometry.h"

void  knifeUpdate(bool touched, Vec2 pt, float dt);
bool  knifeTryCut(Vec2& a, Vec2& b);      // candidate cut segment this frame
void  knifeRegisterCut();                 // call when a cut actually landed

Vec2  knifeTip();
float knifeSpeed();
bool  knifeTouched();

void    knifeBladePoly(Poly& out);        // world-space, 4 pts
void    knifeHandlePoly(Poly& out);       // world-space, 4 pts
uint8_t knifeTrail(Vec2* buf, uint8_t maxN);   // newest-first, returns count
