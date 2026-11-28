// Reference copy of the CYD TFT_eSPI config that MUST live at
//   libraries/TFT_eSPI/User_Setup.h
// TFT_eSPI is configured by a header inside the library, and a library update
// will silently wipe it (the library even warns about this). If that happens,
// copy this file back over libraries/TFT_eSPI/User_Setup.h.
//
// This copy is documentation only — the compiler reads the one in the library
// folder, never this one. Keep the two in sync by hand.
// -----------------------------------------------------------------------------

#define USER_SETUP_INFO "CYD_ESP32-2432S028R"

#define ILI9341_2_DRIVER
//#define ST7789_DRIVER

#define TFT_WIDTH  240
#define TFT_HEIGHT 320

#define TFT_RGB_ORDER TFT_BGR

#define TFT_INVERSION_OFF
//#define TFT_INVERSION_ON

#define USE_HSPI_PORT

#define TFT_MISO 12
#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_CS   15
#define TFT_DC    2
#define TFT_RST  -1

#define TFT_BL   21
#define TFT_BACKLIGHT_ON HIGH

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_GFXFF
#define SMOOTH_FONT

// 80 MHz shimmers on this panel; ESP32 SPI has nothing between 40 and 80. See
// the library copy of this file and Renderer.h for the full story.
#define SPI_FREQUENCY       40000000
#define SPI_READ_FREQUENCY  20000000
#define SPI_TOUCH_FREQUENCY  2500000
