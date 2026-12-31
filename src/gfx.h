// Tiny anti-aliased renderer. A frame is first recorded as a list of shapes, then drawn strip by strip (no RAM for a full
// picture), and only the tiles that differ from what is already on the screen are sent. That is what makes 60 fps possible:
// sending all 320x240 pixels takes 31 ms.
#pragma once
#include <stdint.h>
#include "fonts.h"
extern int SW, SH;                      // current screen size, 320x240 or 240x320
const int STRIP = 12, STRIP_PX = 320 * STRIP, TILE_W = 16, TILE_H = 4;
enum { AL, AC, AR };
void gBegin();                          // start recording
void gClip(int y0, int y1);
int gClip0(); int gClip1();
void gRect(int x, int y, int w, int h, uint32_t c, int a = 255);
void gRound(int x, int y, int w, int h, int r, uint32_t c, int a = 255);
int gWidth(const Font& f, const char* s);
void gText(int x, int y, const char* s, const Font& f, uint32_t c, int al = AL, int maxw = 0, int a = 255); // y = middle of capitals
void gIcon(int cx, int cy, int ic, const Font& f, uint32_t c, int a = 255);
// Sends w*h pixels (byte-swapped, ready for the display). gWait() returns once the previous buffer may be reused.
struct GfxOut { void (*push)(int x, int y, int w, int h, const uint16_t* px); void (*wait)(); };
void gFlush(const GfxOut& o, uint16_t* draw, uint16_t* send, int force);   // force: 0 = changes only, 1..G_BANDS = also that part of the screen, G_ALL. both buffers STRIP_PX pixels, send must be DMA capable
const int G_BANDS = 5, G_ALL = -1;
struct GfxStat { uint32_t px, windows, strips, ops, text; bool overflow; };
extern GfxStat gStat;                   // about the last frame
