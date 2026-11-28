// =============================================================================
//  Renderer.h  —  banded sprite renderer
// =============================================================================
//
//  A full 320x240 16-bit framebuffer is 153,600 bytes — larger than the biggest
//  free DRAM block on this board (~110 KB measured). Instead we allocate ONE
//  320x120 sprite (76,800 bytes) at boot and reuse it for two horizontal bands.
//  Everything is drawn into the sprite shifted by -bandTop; drawScene() culls
//  whole objects that miss the current band, and a band with nothing in it (and
//  nothing last frame) is not pushed at all.
//
//  Measured cost breakdown on hardware (SPI @ 40 MHz, the highest clean clock):
//      fill 0.9 ms  +  draw 4.3 ms  +  push 33 ms  =  ~38 ms  (~26 fps)
//  It is entirely SPI-transfer-bound — pushing 154 KB of pixels per frame. The
//  cull/skip work is real but the push dominates, so ~30 fps is the ceiling
//  short of dirty-rectangle rendering. That's fine: the sim runs a fixed 30 Hz
//  timestep regardless of render rate, so motion doesn't feel like 26 fps.
//  (80 MHz SPI would roughly halve the push but visibly shimmers on this panel.)
// =============================================================================

#pragma once
#include "Geometry.h"

// Initialise the display + backlight and allocate the band sprite.
// Returns false if createSprite() fails — caller must halt loudly.
bool renderInit();

// Draw one full frame: plate, cake pieces, hair, knife, trail.
void renderFrame();
