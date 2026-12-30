#include "gfx.h"
#include <math.h>
#include <initializer_list>
#include <string.h>
Gfx gx = {nullptr, 0, 0, 0, SH};
void gClip(int a, int b) { gx.cy0 = a; gx.cy1 = b; }
static inline uint16_t to565(uint32_t c) {   // nearest, not truncated, so blended edges keep their hue
  return ((c >> 16 & 255) * 31 + 127) / 255 << 11 | ((c >> 8 & 255) * 63 + 127) / 255 << 5 | ((c & 255) * 31 + 127) / 255;
}
static inline void px(uint16_t* p, uint32_t c, int a) {
  if (a >= 255) { *p = to565(c); return; }
  uint32_t d = *p, r = d >> 11, g = d >> 5 & 63, b = d & 31; int ia = 255 - a;
  r = ((r * 255 / 31) * ia + (c >> 16 & 255) * a) / 255; g = ((g * 255 / 63) * ia + (c >> 8 & 255) * a) / 255; b = ((b * 255 / 31) * ia + (c & 255) * a) / 255;
  *p = to565(r << 16 | g << 8 | b);
}
static inline int top() { return gx.oy > gx.cy0 ? gx.oy : gx.cy0; }
static inline int bot() { int b = gx.oy + gx.h; return b < gx.cy1 ? b : gx.cy1; }
void gRect(int x, int y, int w, int h, uint32_t c, int a) {
  int x1 = x + w, y1 = y + h; if (x < 0) x = 0; if (x1 > SW) x1 = SW; if (y < top()) y = top(); if (y1 > bot()) y1 = bot();
  uint16_t k = to565(c);
  for (; y < y1; y++) { uint16_t* p = gx.buf + (y - gx.oy) * SW; if (a >= 255) for (int i = x; i < x1; i++) p[i] = k; else for (int i = x; i < x1; i++) px(p + i, c, a); }
}
void gRound(int x, int y, int w, int h, int r, uint32_t c, int a) {
  gRect(x, y + r, w, h - 2 * r, c, a);
  for (int j = 0; j < r; j++) {
    int ya = y + j, yb = y + h - 1 - j; bool A = ya >= top() && ya < bot(), B = yb >= top() && yb < bot(); if (!A && !B) continue;
    if (A) gRect(x + r, ya, w - 2 * r, 1, c, a);
    if (B) gRect(x + r, yb, w - 2 * r, 1, c, a);
    for (int i = 0; i < r; i++) {
      float d = r - hypotf(r - i - .5f, r - j - .5f) + .5f; if (d <= 0) continue;
      int k = d >= 1 ? a : (int)(d * a);
      for (int X : {x + i, x + w - 1 - i}) if (X >= 0 && X < SW) { if (A) px(gx.buf + (ya - gx.oy) * SW + X, c, k); if (B) px(gx.buf + (yb - gx.oy) * SW + X, c, k); }
    }
  }
}
static int glyphIx(const Font& f, const char*& s) {
  uint8_t c = *s++; if (c >= 32 && c < 127) return c - 32;
  if (c == 0xC2 && (uint8_t)*s == 0xB7) { s++; return 95; }
  if (c == 0xE2 && (uint8_t)s[0] == 0x80 && (uint8_t)s[1] == 0xA6) { s += 2; return 96; }
  while (((uint8_t)*s & 0xC0) == 0x80) s++;
  return '?' - 32;
}
int gWidth(const Font& f, const char* s) { int w = 0; while (*s) w += f.gl[glyphIx(f, s)].adv; return (w + 8) >> 4; }
static void glyph(const Font& f, const Glyph& g, int x, int base, uint32_t c, int a) {
  int X = x + g.x, Y = base + g.y; if (Y + g.h <= top() || Y >= bot()) return;
  const uint8_t* b = f.bits + g.off; int i = 0;
  for (int r = 0; r < g.h; r++) {
    if (Y + r < top() || Y + r >= bot()) { i += g.w; continue; }
    uint16_t* p = gx.buf + (Y + r - gx.oy) * SW;
    for (int q = 0; q < g.w; q++, i++) { int v = (i & 1 ? b[i >> 1] >> 4 : b[i >> 1] & 15) * 17; if (v && X + q >= 0 && X + q < SW) px(p + X + q, c, a >= 255 ? v : v * a / 255); }
  }
}
void gText(int x, int y, const char* s, const Font& f, uint32_t c, int al, int maxw, int a) {
  int base = y + (f.cap + 1) / 2; if (base + 10 < top() || base - 26 > bot()) return;
  bool cut = maxw && gWidth(f, s) > maxw; int lim = maxw * 16 - (cut ? f.gl[96].adv : 0);
  if (al) { int w = cut ? maxw : gWidth(f, s); x -= al == AR ? w : w / 2; }
  int px16 = x * 16;
  while (*s) { const Glyph& g = f.gl[glyphIx(f, s)]; if (cut && px16 - x * 16 + g.adv > lim) { glyph(f, f.gl[96], (px16 + 8) >> 4, base, c, a); return; } glyph(f, g, (px16 + 8) >> 4, base, c, a); px16 += g.adv; }
}
void gIcon(int cx, int cy, int ic, const Font& f, uint32_t c, int a) { const Glyph& g = f.gl[ic]; glyph(f, g, cx - g.w / 2 - g.x, cy - g.h / 2 - g.y, c, a); }
