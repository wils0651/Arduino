// =============================================================================
//  Config.h  —  one place for every number worth tuning
// =============================================================================
//
//  House style (see CatFeeder_v3.ino): all pins and tunables in a config block
//  at the top. This app lives or dies on feel, and feel comes from constants,
//  so every one of them is here — tuning is an edit-and-reflash loop, not a hunt.
//
//  The ones most likely to need hand-tuning on real hardware:
//    HAIR_DAMPING / HAIR_STIFFNESS   limp noodles vs springy hair
//    CUT_MIN_SPEED                   too low: a resting finger slices;
//                                    too high: deliberate cuts don't register
//    MIN_PIECE_AREA                  smallest slice that isn't a crumb
//    TOUCH_RAW_*                     MUST come from the calibration pass
// =============================================================================

#pragma once
#include <Arduino.h>

// ---- Screen ---------------------------------------------------------------
// Display pins are in libraries/TFT_eSPI/User_Setup.h. Rotation 1 = landscape
// with the USB socket on the left. If the smoke test comes up portrait or
// mirrored, try 3.
#define SCREEN_ROTATION 1
constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 240;

#define PIN_BACKLIGHT 21   // active HIGH (also TFT_BL); driven in renderInit()

// ---- Touch (XPT2046 on its own SPI bus / VSPI) --------------------------
#define PIN_TOUCH_CLK  25
#define PIN_TOUCH_MOSI 32
#define PIN_TOUCH_MISO 39   // input-only pin, fine for MISO
#define PIN_TOUCH_CS   33
#define PIN_TOUCH_IRQ  36

// XPT2046_Touchscreen rotation is INDEPENDENT of the display rotation.
// Verified 2026-09-07 on Tim's unit: with rotation 1, raw X -> screen X and
// raw Y -> screen Y, neither axis mirrored (top-left corner reads low/low, ~460
// / ~590; bottom-right reads high/high, ~3700 / ~3380).
#define TOUCH_ROTATION 1

// Raw ADC extents — measured 2026-09-08 from firm corner-press captures on Tim's
// unit (values pulled toward centre vs a light edge drag, which is what a real
// game touch does). Fitted to the three well-behaved corners; the top-left
// corner reads far inside (~935/~1116) on this panel — bezel/flex-cable
// distortion that a linear map can't correct — so a touch in the extreme
// top-left lands ~50px short. Doesn't matter here: the cake is centre-screen.
// Re-run CydSmokeTest CALIBRATE 1 if the panel is ever swapped.
constexpr int   TOUCH_RAW_MIN_X   = 380;
constexpr int   TOUCH_RAW_MAX_X   = 3600;
constexpr int   TOUCH_RAW_MIN_Y   = 500;
constexpr int   TOUCH_RAW_MAX_Y   = 3620;
constexpr int   TOUCH_Z_THRESHOLD = 350;    // discard samples softer than this
constexpr float TOUCH_SMOOTH_ALPHA = 0.5f;  // exp. smoothing; resistive is noisy

// ---- RGB LED (active LOW) ---------------------------------------------------
#define PIN_LED_R 4
#define PIN_LED_G 16
#define PIN_LED_B 17
constexpr uint32_t LED_FLASH_MSEC = 90;     // non-blocking pulse on a landed cut

// ---- Render ---------------------------------------------------------------
// One 320x120 sprite (76,800 bytes) reused for 2 horizontal bands. Larger bands
// = fewer full-scene redraws and fewer pushSprite calls; 2 is the sweet spot
// given the ~110 KB largest free DRAM block (a full 320x240 sprite won't fit).
// drawScene() culls objects that don't touch the current band.
constexpr int BAND_H    = 120;
constexpr int NUM_BANDS = SCREEN_H / BAND_H;
constexpr int TARGET_FPS = 30;              // fixed physics timestep
constexpr int MAX_STEPS_PER_FRAME = 5;      // catch-up cap after a stall

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

constexpr uint16_t COLOR_BG       = RGB565( 28,  32,  46);
constexpr uint16_t COLOR_PLATE    = RGB565(184, 190, 202);
constexpr uint16_t COLOR_SPONGE   = RGB565(240, 200, 150);
constexpr uint16_t COLOR_FROSTING = RGB565(250, 244, 250);
constexpr uint16_t COLOR_HAIR     = RGB565( 92,  56,  30);
constexpr uint16_t COLOR_BLADE    = RGB565(212, 216, 224);
constexpr uint16_t COLOR_HANDLE   = RGB565(120,  72,  40);
constexpr uint16_t COLOR_TRAIL    = RGB565(255, 255, 255);

// ---- Cake --------------------------------------------------------------
constexpr int   MAX_PIECES   = 12;
constexpr int   MAX_POLY_PTS = 12;          // convex; reject a cut that overflows
constexpr float MIN_PIECE_AREA = 260.0f;    // px^2; slivers below this are rejected
constexpr float CAKE_RESET_AREA_FRAC = 0.15f; // remainder topples below 15% of orig
constexpr uint32_t RESPAWN_DELAY_MSEC = 900;
constexpr float FROSTING_H = 12.0f;         // frosting band thickness, cake space

constexpr float GRAVITY    = 900.0f;        // px/s^2, falling pieces
constexpr float FLING_SPEED = 130.0f;       // px/s kick on the smaller half
constexpr float FLING_POP   = 60.0f;        // px/s extra upward pop
constexpr float FLING_SPIN  = 5.5f;         // rad/s
constexpr float WOBBLE_SPIN = 1.4f;         // rad/s brief wobble on the half that stays

// Uncomment for the pure Fruit-Ninja version: both halves fly, airborne
// pieces can be re-cut mid-flight.
//#define BOTH_HALVES_FLY

// ---- Cut detection -------------------------------------------------------
constexpr float    CUT_MIN_SPEED     = 260.0f;  // px/s tip speed to arm a cut
constexpr uint32_t CUT_COOLDOWN_MSEC = 140;     // between landed cuts
constexpr int      TRAIL_LEN         = 16;      // fading tip-position trail

// ---- Knife ---------------------------------------------------------------
constexpr float KNIFE_BLADE_LEN = 46.0f;
constexpr float KNIFE_BLADE_W   = 9.0f;
constexpr float KNIFE_HANDLE_LEN = 30.0f;
constexpr float KNIFE_HANDLE_W   = 6.0f;
constexpr float KNIFE_REST_ANGLE = -2.36f;      // ~-135deg: handle up-and-right
constexpr float KNIFE_POS_SMOOTH = 0.55f;
constexpr float KNIFE_VEL_SMOOTH = 0.4f;
constexpr float KNIFE_ANGLE_SMOOTH = 0.5f;
constexpr float KNIFE_ANGLE_MIN_SPEED = 90.0f;  // below this, ease back to rest angle

// ---- Hair --------------------------------------------------------------
constexpr int   MAX_STRANDS = 28;
constexpr int   HAIR_SEGS   = 4;                // points per strand (root + 3)
constexpr float HAIR_SEG_LEN = 5.0f;
constexpr int   HAIR_CONSTRAINT_ITERS = 3;
constexpr float HAIR_DAMPING   = 0.90f;         // verlet velocity retention
constexpr float HAIR_STIFFNESS = 0.16f;         // 0..1 pull back toward rest pose
constexpr float HAIR_GRAVITY   = 640.0f;        // px/s^2
constexpr float HAIR_PUSH_RADIUS = 22.0f;       // blade parts hair within this
constexpr float HAIR_PUSH_GAIN   = 0.010f;      // extra push per px/s of blade speed
constexpr float HAIR_PUSH_MAX    = 6.0f;        // px/frame clamp
constexpr float CUT_SHOCK_RADIUS  = 60.0f;      // strands within this whip on a cut
constexpr float CUT_SHOCK_IMPULSE = 34.0f;      // px/frame velocity kick
constexpr float CUT_SHOCK_JITTER  = 10.0f;      // randomised component
