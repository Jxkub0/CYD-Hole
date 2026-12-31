// ESP32-2432S028 display.
// Default "Type A" is an ST7789 that doesn't report its ID, as on the board this was fixed with. It is started with the
// ILI9341 sequence, which is proven to work there, but whose 0xC0=0x23 sets the ST7789's XBGR, XMV and XGS bits: rows/columns
// and red/blue come out swapped and the picture mirrored. Sending MADCTL without MV and BGR cancels all three.
// (Starting that board with the ST7789 sequence + software reset + ID reads, as 1.1.1 did, gave a white screen.)
#pragma once
#define LGFX_ESP32_2432S028
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <LGFX_AUTODETECT.hpp>
enum { PANEL_A, PANEL_ILI9341, PANEL_ST7789, PANEL_A_OLDTONE, PANEL_N };   // stored in settings, keep the order
enum { COL_INVERT = 1, COL_SWAP = 2 };
struct FallbackLcd : lgfx::LGFX_Device {     // when autodetect finds nothing
  lgfx::Panel_ILI9341 p; lgfx::Bus_SPI b; lgfx::Light_PWM l; lgfx::Touch_XPT2046 t;
  FallbackLcd() {
    { auto c = b.config(); c.spi_host = HSPI_HOST; c.freq_write = 40000000; c.freq_read = 16000000; c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = 12; c.pin_dc = 2; b.config(c); p.setBus(&b); }
    { auto c = p.config(); c.pin_cs = 15; c.pin_rst = -1; c.pin_busy = -1; c.offset_rotation = 2; c.bus_shared = false; c.readable = false; p.config(c); }
    { auto c = l.config(); c.pin_bl = 21; c.pwm_channel = 7; c.freq = 12000; l.config(c); p.setLight(&l); }
    { auto c = t.config(); c.x_min = 300; c.x_max = 3900; c.y_min = 3700; c.y_max = 200; c.pin_int = -1; c.bus_shared = false; c.spi_host = -1; c.pin_sclk = 25; c.pin_mosi = 32; c.pin_miso = 39; c.pin_cs = 33; t.config(c); p.setTouch(&t); }
    setPanel(&p);
  }
};
struct CydSt : lgfx::Panel_ST7789 { CydSt() { _cfg.pin_cs = 15; _cfg.pin_rst = _cfg.pin_busy = -1; _cfg.bus_shared = false; } };
static lgfx::LGFX_Device* lcdp; static lgfx::Panel_Device* basePanel; static bool chipIsSt = false; static int panelType = PANEL_A;
// The ILI9341 sequence also leaves its own gamma, VCOM offset and power-timing values in the ST7789, which distorts greys and can
// shimmer. Put back the ST7789's defaults for those, and an ST7789 gamma curve.
static void lcdTone() {
  static const uint8_t t[] = {0xC5, 1, 0x20, 0xC7, 1, 0x00, 0xE8, 1, 0x93,
    0xE0, 14, 0xD0,0x00,0x02,0x07,0x0A,0x28,0x32,0x44,0x42,0x06,0x0E,0x12,0x14,0x17,
    0xE1, 14, 0xD0,0x00,0x02,0x07,0x0A,0x28,0x31,0x54,0x47,0x0E,0x1C,0x17,0x1B,0x1E, 0};
  lcdp->startWrite(); for (const uint8_t* p = t; *p;) { lcdp->writeCommand(*p++); for (int n = *p++; n--;) lcdp->writeData(*p++); } lcdp->endWrite();
}
// Orientation and colours. Everything after the start sequence goes through here.
static void lcdOrient(int type, int rot, int colour) {
  static const uint8_t lg[] = {1, 3, 2, 0}; int g = lg[rot]; lcdp->setRotation(g); lcdp->invertDisplay(colour & COL_INVERT); int mad = -1;
  if ((type == PANEL_A || type == PANEL_A_OLDTONE) && !chipIsSt) { static const uint8_t m[] = {0x90, 0x44, 0x20, 0xF4}; mad = m[rot] | (colour & COL_SWAP ? 0x08 : 0); }   // see top of file
  else if (colour & COL_SWAP) { static const uint8_t m[] = {0x00, 0x64, 0xD4, 0xB0}; mad = m[(g + (type == PANEL_ILI9341 ? 2 : 0)) & 3]; }
  if (mad >= 0) { lcdp->startWrite(); lcdp->writeCommand(0x36); lcdp->writeData(mad); lcdp->endWrite(); }
}
static void lcdFirstStart() {
  lcdp = new LGFX(); bool ok = lcdp->init() && lcdp->width() > 0; if (!ok) { delete lcdp; lcdp = new FallbackLcd(); lcdp->init(); }
  basePanel = lcdp->getPanel(); chipIsSt = ok && basePanel->config().offset_rotation == 0;   // autodetect sets 2 for ILI9341, 0 for a chip that says it's an ST7789
  Serial.printf("display: %s\n", !ok ? "no ID" : chipIsSt ? "reports ST7789" : "looks like ILI9341");
}
static void lcdType(int type, bool first = false) {   // C is the genuine ST7789 start sequence, the others share one
  static CydSt* st = nullptr; panelType = type; bool c = type == PANEL_ST7789 && !chipIsSt;   if (c) { if (!st) { st = new CydSt; st->setBus(basePanel->getBus()); st->setLight(basePanel->getLight()); st->setTouch(basePanel->getTouch()); } lcdp->setPanel(st); st->init(false); }
  else { if (!first) { lcdp->setPanel(basePanel); basePanel->init(false); } if (type == PANEL_A && !chipIsSt) lcdTone(); }
}
