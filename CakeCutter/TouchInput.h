// =============================================================================
//  TouchInput.h  —  XPT2046 on its OWN SPI bus, smoothing, pressure gating
// =============================================================================
//
//  The display and the touch controller are on SEPARATE SPI buses on this board
//  — the single most common thing people get wrong on CYD bring-up. Touch gets
//  its own SPIClass instance with its own pins, and we use XPT2046_Touchscreen
//  rather than TFT_eSPI's built-in touch support.
//
//  A raw resistive panel needs two things this module adds: exponential
//  smoothing of the point (readings are noisy) and pressure gating (discard
//  samples whose z is below TOUCH_Z_THRESHOLD). Raw -> screen mapping uses the
//  TOUCH_RAW_* calibration constants from Config.h.
// =============================================================================

#pragma once
#include "Geometry.h"

void touchInit();

// Smoothed, calibrated screen-space point. Returns false when nothing is
// pressed (and resets the smoother so the next touch starts clean).
bool touchRead(Vec2& outScreen, float& outZ);

// Raw ADC values straight from the controller — used by the calibration pass.
bool touchReadRaw(int16_t& x, int16_t& y, int16_t& z);
