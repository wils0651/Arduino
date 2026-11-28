# Wiring & bring-up: ESP32-2432S028R "Cheap Yellow Display" (CYD)

2.8" 320x240 SPI TFT + XPT2046 **resistive** touch, all on one board. Nothing to
wire by hand — the display and touch panel are already connected on the PCB. This
file is the pin reference and the bring-up procedure.

## Pin table

The pin map below is the widely-published CYD assignment. **Treat it as a
starting point to be confirmed by the smoke test** — board revisions differ.

| Function | GPIO | Notes |
|---|---|---|
| TFT MISO / MOSI / SCLK | 12 / 13 / 14 | display is on **HSPI** |
| TFT CS / DC / RST | 15 / 2 / -1 | RST tied to board reset |
| TFT backlight | 21 | active HIGH — screen stays black until this is driven |
| Touch CLK / MOSI / MISO | 25 / 32 / 39 | touch is on a **separate** bus (VSPI) |
| Touch CS / IRQ | 33 / 36 | |
| RGB LED R / G / B | 4 / 16 / 17 | active LOW |
| LDR | 34 | unused here |

Display pins are set in `libraries/TFT_eSPI/User_Setup.h` (vendored). Everything
else is in `Config.h`. If you rewire nothing — which is the normal case — you
still have to run the calibration pass (below) to fill in `TOUCH_RAW_*`.

```
        ESP32-2432S028R (landscape, USB on the left)

        +----------------------------------------------+
        |  [USB]                                       |
        |                                              |
        |         320 x 240  ILI9341 / ST7789          |
        |         display  -> HSPI  12/13/14           |
        |         backlight -> GPIO 21 (HIGH)          |
        |                                              |
        |         XPT2046 touch -> VSPI  25/32/39      |
        |         touch CS/IRQ  -> 33/36              |
        +----------------------------------------------+
           RGB LED 4/16/17 (active LOW)   LDR 34
```

## Why display and touch are on two different SPI buses

This is the defining quirk of the board and the single most common thing people
get wrong on CYD bring-up. `XPT2046_Touchscreen` gets its **own `SPIClass`
instance** (`TouchInput.cpp`), initialised with its own pins — it does **not**
share TFT_eSPI's bus and we do **not** use TFT_eSPI's built-in touch. If touch
reads garbage, this is almost always why.

## Bring-up status (2026-09-08) — DONE

Fully brought up and verified on Tim's unit.
- CH340 on `/dev/ttyUSB0`, esp32 core 3.3.11, sketches compile/upload via the
  `arduino-cli` bundled in the IDE AppImage (`--fqbn esp32:esp32:esp32`).
- Display: `ILI9341_2_DRIVER` / `TFT_INVERSION_OFF` / `TFT_RGB_ORDER TFT_BGR` all
  confirmed correct via the R/G/B smoke test.
- Touch: bus healthy, calibrated from firm corner presses (`TOUCH_RAW_*` in
  `Config.h`), `TOUCH_ROTATION 1` verified. Known limit: the extreme **top-left**
  corner can't be reached — that corner reads far inside its true extreme on this
  panel (bezel / touch-flex distortion) and a linear 2-point calibration can't
  fix one skewed corner without throwing the other three off. Doesn't matter —
  the cake is centre-screen.
- Renderer: 320x120 / 2-band sprite, per-object band culling, empty-band skip.
  **SPI at 40 MHz** (80 MHz shimmers on this panel; ESP32 has nothing between).
  ~26 fps at rest — entirely SPI-transfer-bound (33 ms to push 154 KB/frame;
  drawing is only 4 ms). ~30 fps is the ceiling without dirty-rect rendering; the
  fixed 30 Hz sim timestep keeps motion smooth regardless. Verified: 144 cuts
  and ~20 respawns over a 3.5-min session, heap dead flat, no crashes; cut halves
  and hair confirmed good on screen.

## Bring-up procedure — do this in order

### 0. Plug the board in
Most CYD units use a CH340 bridge and appear as `/dev/ttyUSB0`. This account is
already in `dialout`. If no device node shows up: `dmesg | tail` and `lsusb`.

### 1. ESP32 core
Arduino IDE -> Preferences -> Additional board manager URLs:
`https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`
Install "esp32 by Espressif". Board target: **ESP32 Dev Module**. (Already
installed as esp32 core 3.3.11.)

### 2. Sketchbook location
Point the IDE's sketchbook at `Microcontrollers/Arduino` so the vendored
`libraries/` folder (`TFT_eSPI`, `XPT2046_Touchscreen`, alongside `PubSubClient`
etc.) is picked up. TFT_eSPI is configured by editing a header **inside the
library** — that's why it's vendored, and why `libraries/TFT_eSPI/User_Setup.h`
is checked in. A reference copy is at `CakeCutter/User_Setup.h`; if a library
update wipes the library one, copy the reference back.

### 3. Smoke test — `CydSmokeTest/CydSmokeTest.ino`, `CALIBRATE 0`
Flash it. Expect the screen to cycle red / green / blue, one second each, with
raw touch coords on Serial (115200) when you press.
- **Black screen** -> backlight (GPIO 21) not HIGH, or `User_Setup.h` not
  selected. See traps below.
- **Garbage / shifted** -> wrong controller. Swap `ILI9341_2_DRIVER` ->
  `ST7789_DRIVER` in `User_Setup.h`.
- **Red shows cyan** -> comment `TFT_INVERSION_OFF`, uncomment
  `TFT_INVERSION_ON`.
- **Red/blue swapped** -> `TFT_RGB_ORDER TFT_RGB`.
- Wrong orientation -> change `SCREEN_ROTATION` (1 or 3 for landscape).

### 4. Calibration — `CydSmokeTest`, set `CALIBRATE 1`
Free-scribble mode: press and drag over the **whole** panel — every edge, all
four corners — for ~15 s. Raw samples stream to Serial with a running min/max.
When the extents stop growing, write them into `Config.h`:
`TOUCH_RAW_MIN_X / MAX_X / MIN_Y / MAX_Y`. Then re-flash `CALIBRATE 0` and confirm
the mapped point lands under your finger across the whole panel. If an axis is
mirrored, flip that axis' min/max or change `TOUCH_ROTATION` (independent of
`SCREEN_ROTATION`). A directed check: hold the top-left corner (should read low
raw X + low raw Y), then bottom-right (high + high).

### 5. `CakeCutter` — bring it up in stages
See the "Verification" section of the plan. Short version:
1. Static scene — plate + cake + hair at rest + knife tracks finger, no seam
   between the two bands. Watch `free heap after createSprite()`,
   `render=<us>/frame` and `fps=` on Serial (expect ~43 fps at rest).
2. Slow deliberate cuts — exactly one cut per swipe, both halves sane convex
   shapes, slivers rejected. The RGB LED blips blue on every landed cut.
3. Fast cuts — shards tumble and fall off, hair whips on the cut and rides the
   falling piece, cake respawns once whittled past ~15%.
4. Soak — leave it slicing for several minutes; `heap=` on Serial must be flat.

## Known bring-up traps

- **Black screen.** Backlight (GPIO 21) never driven HIGH, or `User_Setup.h` not
  actually selected in `User_Setup_Select.h` (line 47 includes it by default —
  don't uncomment another setup).
- **Wrong controller.** Some revisions ship ST7789 instead of ILI9341. Garbage or
  shifted output -> swap the driver `#define`.
- **Inverted colours.** Some panels need `TFT_INVERSION_ON`. Red comes up cyan.
- **Mirrored / swapped touch axes.** Touch rotation is independent of display
  rotation. Check all four corners during calibration, not just one.
- **Touch reads garbage.** The touch `SPIClass` wasn't given its own pins and is
  quietly sharing the display bus.
- **GPIO 0 / 2 / 12 are strapping pins** — already committed to the display here;
  don't repurpose them. GPIO 12 must not be pulled high at boot.
- **Brownout / boot loop on Serial** at stage 1 -> the backlight is browning out
  a marginal USB supply. Try a better cable / port.

## Files

| File | What |
|---|---|
| `CakeCutter.ino` | `setup()` / `loop()`, fixed-timestep driver, FPS + heap tracing |
| `Config.h` | pin map, RGB565 palette, every physics / tuning constant |
| `Geometry.h/.cpp` | `Vec2`, fixed-capacity convex `Poly`, half-plane clip, area, centroid |
| `Cake.h/.cpp` | `Piece` (sponge + frosting sub-polys), `cakeCut()`, gravity, respawn |
| `Hair.h/.cpp` | strand array, verlet update, blade push, cut shockwave, re-rooting |
| `Knife.h/.cpp` | blade/handle polygon, pose from touch, swipe trail, cut trigger |
| `TouchInput.h/.cpp` | XPT2046 on its own SPI bus, smoothing, pressure gating |
| `Renderer.h/.cpp` | banded sprite renderer (one 320x120 sprite, reused 2x, per-object band culling) |
| `User_Setup.h` | reference copy of the vendored `libraries/TFT_eSPI/User_Setup.h` |
