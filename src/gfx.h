// Tiny anti-aliased renderer. The screen is drawn in horizontal strips (no RAM for a full frame, and no flicker).
#pragma once
#include <stdint.h>
#include "fonts.h"
const int SW = 320, SH = 240;
struct Gfx { uint16_t* buf; int oy, h, cy0, cy1; };
extern Gfx gx;
enum { AL, AC, AR };
void gClip(int y0, int y1);
void gRect(int x, int y, int w, int h, uint32_t c, int a = 255);
void gRound(int x, int y, int w, int h, int r, uint32_t c, int a = 255);
int gWidth(const Font& f, const char* s);
void gText(int x, int y, const char* s, const Font& f, uint32_t c, int al = AL, int maxw = 0, int a = 255); // y = middle of capitals
void gIcon(int cx, int cy, int ic, const Font& f, uint32_t c, int a = 255);
