#pragma GCC optimize("O2")
#include "gfx.h"
#include <initializer_list>
#include <math.h>
#include <string.h>
#ifdef ARDUINO
#include <esp_attr.h>
#define HOT IRAM_ATTR __attribute__((noinline))
#else
#define HOT
#endif
int SW = 320, SH = 240; GfxStat gStat;
enum { O_RECT, O_ROUND, O_TEXT, O_ICON };
struct Op { int16_t x, y, w, h, y0, y1; uint16_t c, arg; const Font* f; uint8_t k, a, r, pad; };   // y0..y1 = visible lines after clipping; arg = text offset or icon
static const int MAXOP = 300, MAXTXT = 3600;
static Op ops[MAXOP]; static char txt[MAXTXT]; static int nop, ntxt, c0, c1;
static uint32_t opSeen[320 / STRIP + 1], tile[(240 / TILE_W) * (320 / TILE_H + 1)];   // portrait needs the most
static struct { uint16_t* buf; int y0, y1; } B;       // strip being drawn
static inline uint16_t to565(uint32_t c) {   // nearest, not truncated, so blended edges keep their hue
  return ((c >> 16 & 255) * 31 + 127) / 255 << 11 | ((c >> 8 & 255) * 63 + 127) / 255 << 5 | ((c & 255) * 31 + 127) / 255;
}
static inline uint32_t spread(uint32_t c) { return (c | c << 16) & 0x07E0F81F; }
static inline uint16_t mix(uint32_t fs, uint32_t bg, uint32_t a) {   // a = 0..32, all three channels at once
  uint32_t v = (fs * a + spread(bg) * (32 - a) + 0x02008010) >> 5 & 0x07E0F81F; return v | v >> 16;
}
static inline int a32(int a) { return (a * 32 + 127) / 255; }

// ---- recording
void gBegin() { nop = ntxt = 0; c0 = 0; c1 = SH; gStat.overflow = false; }
void gClip(int a, int b) { c0 = a; c1 = b; }
int gClip0() { return c0; } int gClip1() { return c1; }
static Op* add(int k, int x, int y, int w, int h, uint32_t c, int a) {
  int y0 = y > c0 ? y : c0, y1 = y + h < c1 ? y + h : c1; if (y1 > SH) y1 = SH; if (y0 < 0) y0 = 0; if (y0 >= y1 || w <= 0 || a <= 0 || x >= SW || x + w <= 0) return nullptr;
  if (nop == MAXOP) { gStat.overflow = true; return nullptr; }
  Op* o = &ops[nop++]; memset(o, 0, sizeof *o); o->k = k; o->x = x; o->y = y; o->w = w; o->h = h; o->y0 = y0; o->y1 = y1; o->c = to565(c); o->a = a; return o;
}
void gRect(int x, int y, int w, int h, uint32_t c, int a) { int e = x + w; if (x < 0) x = 0; if (e > SW) e = SW; add(O_RECT, x, y, e - x, h, c, a); }
void gRound(int x, int y, int w, int h, int r, uint32_t c, int a) { if (Op* o = add(O_ROUND, x, y, w, h, c, a)) o->r = r; }
static int glyphIx(const char*& s) {
  uint8_t c = *s++; if (c >= 32 && c < 127) return c - 32;
  if (c == 0xC2 && (uint8_t)*s == 0xB7) { s++; return 95; }
  if (c == 0xE2 && (uint8_t)s[0] == 0x80 && (uint8_t)s[1] == 0xA6) { s += 2; return 96; }
  while (((uint8_t)*s & 0xC0) == 0x80) s++;
  return '?' - 32;
}
int gWidth(const Font& f, const char* s) { int w = 0; while (*s) w += f.gl[glyphIx(s)].adv; return (w + 8) >> 4; }
void gText(int x, int y, const char* s, const Font& f, uint32_t c, int al, int maxw, int a) {
  int base = y + (f.cap + 1) / 2; if (base + 10 < c0 || base - 26 > c1) return;
  int full = gWidth(f, s); bool cut = maxw && full > maxw; int w = cut ? maxw : full, lim = maxw * 16 - (cut ? f.gl[96].adv : 0); if (al) x -= al == AR ? w : w / 2;
  int n = strlen(s) + 1, up = 0, dn = 0; if (ntxt + n > MAXTXT) { gStat.overflow = true; return; }
  char* o = txt + ntxt; int adv = 0, len = 0;                 // stored as glyph numbers + 1
  while (*s) { int i = glyphIx(s); if (cut && adv + f.gl[i].adv > lim) i = 96; const Glyph& g = f.gl[i]; if (g.h) { if (g.y < up) up = g.y; if (g.y + g.h > dn) dn = g.y + g.h; } o[len++] = i + 1; adv += g.adv; if (cut && i == 96) break; }
  o[len++] = 0; Op* p = add(O_TEXT, x, base + up, w + 2, dn - up, c, a); if (!p) return; p->arg = ntxt; p->f = &f; p->r = -up; ntxt += len;
}
void gIcon(int cx, int cy, int ic, const Font& f, uint32_t c, int a) { const Glyph& g = f.gl[ic]; if (Op* o = add(O_ICON, cx - g.w / 2, cy - g.h / 2, g.w, g.h, c, a)) { o->arg = ic; o->f = &f; } }

// ---- drawing
static void HOT fill(int x, int w, int y0, int y1, uint32_t c, int a) {
  if (w <= 0) return;
  for (int y = y0; y < y1; y++) {
    uint16_t* p = B.buf + (y - B.y0) * SW + x; int n = w;
    if (a >= 32) { if ((uintptr_t)p & 2) { *p++ = c; n--; } uint32_t* q = (uint32_t*)p; uint32_t cc = c | c << 16; int m = n >> 1; while (m >= 4) { q[0] = q[1] = q[2] = q[3] = cc; q += 4; m -= 4; } while (m--) *q++ = cc; if (n & 1) *(uint16_t*)q = c; }
    else { uint32_t fs = spread(c); uint32_t was = 0x10000; uint16_t r = 0; while (n--) { if (*p != was) { was = *p; r = mix(fs, was, a); } *p++ = r; } }
  }
}
static void HOT glyph(const Font& f, const Glyph& g, int x, int Y, int y0, int y1, uint32_t c, int a) {   // Y = top line of the glyph
  const uint8_t* b = f.bits + g.off; int r0 = y0 > Y ? y0 - Y : 0, r1 = y1 - Y < g.h ? y1 - Y : g.h; uint32_t fs = spread(c);
  for (int r = r0; r < r1; r++) {
    uint16_t* p = B.buf + (Y + r - B.y0) * SW + x; int i = r * g.w;
    for (int q = 0; q < g.w; q++, i++) {
      int v = i & 1 ? b[i >> 1] >> 4 : b[i >> 1] & 15; if (!v || (unsigned)(x + q) >= (unsigned)SW) continue;
      if (v == 15 && a >= 255) p[q] = c; else { v = a >= 255 ? (v * 32 + 7) / 15 : (v * a * 32 + 1912) / 3825; p[q] = mix(fs, p[q], v); }
    }
  }
}
static void corners(const Op& o, int y0, int y1) {
  static uint8_t cov[16][16][16]; static uint16_t have = 0; int r = o.r; if (r > 15) r = 15;
  if (!(have >> r & 1)) { have |= 1 << r; for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) { float d = r - hypotf(r - i - .5f, r - j - .5f) + .5f; cov[r][j][i] = d <= 0 ? 0 : d >= 1 ? 255 : (int)(d * 255); } }
  uint32_t fs = spread(o.c); int a = a32(o.a);
  int m0 = o.y + r, m1 = o.y + o.h - r; if (m0 < y0) m0 = y0; if (m1 > y1) m1 = y1; if (m0 < m1) fill(o.x < 0 ? 0 : o.x, o.w, m0, m1, o.c, a);
  for (int j = 0; j < r; j++) for (int y : {o.y + j, o.y + o.h - 1 - j}) {
    if (y < y0 || y >= y1) continue;
    fill(o.x + r, o.w - 2 * r, y, y + 1, o.c, a); uint16_t* p = B.buf + (y - B.y0) * SW;
    for (int i = 0; i < r; i++) { int k = cov[r][j][i]; if (!k) continue; k = a32(k * o.a / 255); for (int X : {o.x + i, o.x + o.w - 1 - i}) if (X >= 0 && X < SW) p[X] = mix(fs, p[X], k); }
  }
}
static void drawOps(uint16_t* buf, int y, int h) {
  B = {buf, y, y + h};
  for (int i = 0; i < nop; i++) {
    const Op& o = ops[i]; int y0 = o.y0 > B.y0 ? o.y0 : B.y0, y1 = o.y1 < B.y1 ? o.y1 : B.y1; if (y0 >= y1) continue;
    if (o.k == O_RECT) fill(o.x, o.w, y0, y1, o.c, a32(o.a)); else if (o.k == O_ROUND) corners(o, y0, y1);
    else if (o.k == O_ICON) glyph(*o.f, o.f->gl[o.arg], o.x, o.y, y0, y1, o.c, o.a);
    else { int px16 = o.x * 16, base = o.y + o.r; for (const char* s = txt + o.arg; *s; s++) { const Glyph& g = o.f->gl[(uint8_t)*s - 1]; int Y = base + g.y; if (g.h && Y < y1 && Y + g.h > y0) glyph(*o.f, g, ((px16 + 8) >> 4) + g.x, Y, y0, y1, o.c, o.a); px16 += g.adv; } }
  }
}
static inline uint32_t hmix(uint32_t h, uint32_t v) { h = (h << 5 | h >> 27) ^ v; return h * 0x9E3779B1u; }
static uint32_t HOT tileHash(const uint16_t* p, int h) { uint32_t v = 0x1234567; for (; h--; p += SW) { const uint32_t* q = (const uint32_t*)p; for (int i = 0; i < TILE_W / 2; i++) v = hmix(v, q[i]); } return v ^ v >> 15; }
static uint16_t* HOT pack(uint16_t* d, const uint16_t* s, int w, int h) {   // also swaps bytes for the display
  for (; h--; s += SW) { const uint32_t* q = (const uint32_t*)s; uint32_t* e = (uint32_t*)d; for (int i = w >> 1; i--;) { uint32_t v = *q++; *e++ = (v & 0x00FF00FF) << 8 | (v >> 8 & 0x00FF00FF); } d = (uint16_t*)e; }
  return d;
}
void gFlush(const GfxOut& o, uint16_t* draw, uint16_t* send, int force) {
  static uint32_t oh[MAXOP]; gStat.px = gStat.windows = gStat.strips = 0; gStat.ops = nop; gStat.text = ntxt; const int cols = SW / TILE_W;
  for (int i = 0; i < nop; i++) { uint32_t w[sizeof(Op) / 4], h = 1; memcpy(w, &ops[i], sizeof w); if (ops[i].k == O_TEXT) { w[3] &= 0xFFFF; for (const char* s = txt + ops[i].arg; *s; s++) h = hmix(h, *s); } for (uint32_t v : w) h = hmix(h, v); oh[i] = h; }
  for (int y = 0, n = 0; y < SH; y += STRIP, n++) {
    int h = SH - y < STRIP ? SH - y : STRIP; bool all = force == G_ALL || (force && n % G_BANDS == force - 1); uint32_t v = 7; for (int i = 0; i < nop; i++) if (ops[i].y0 < y + h && ops[i].y1 > y) v = hmix(v, oh[i]);
    if (!all && v == opSeen[n]) continue;                     // nothing in this strip changed
    opSeen[n] = v; gStat.strips++; drawOps(draw, y, h);
    int rows = (h + TILE_H - 1) / TILE_H;       // changed tiles, row by row
    bool ch[STRIP / TILE_H][320 / TILE_W];
    for (int r = 0; r < rows; r++) for (int c = 0; c < cols; c++) { int th = h - r * TILE_H < TILE_H ? h - r * TILE_H : TILE_H; uint32_t k = tileHash(draw + r * TILE_H * SW + c * TILE_W, th), &t = tile[(y / TILE_H + r) * cols + c]; ch[r][c] = all || k != t; t = k; }
    bool waited = false; uint16_t* d = send;
    auto put = [&](int c, int e, int ty, int th) { if (!waited) { o.wait(); waited = true; } uint16_t* s = d; int w = (e - c) * TILE_W; d = pack(d, draw + ty * SW + c * TILE_W, w, th); o.push(c * TILE_W, y + ty, w, th, s); gStat.px += w * th; gStat.windows++; };
    // Runs of changed tiles. A one-tile gap is cheaper to send than to skip, and so is growing a run downwards when most of it changed.
    for (int r = 0; r < rows; r++) for (int c = 0; c < cols;) {
      if (!ch[r][c]) { c++; continue; }
      int e = c + 1; while (e < cols && (ch[r][e] || (e + 1 < cols && ch[r][e + 1]))) e++;
      int b = r + 1; for (; b < rows; b++) { int k = 0; for (int i = c; i < e; i++) k += ch[b][i]; if (k * 3 < (e - c) * 2) break; for (int i = c; i < e; i++) ch[b][i] = false; }
      int y1 = b * TILE_H < h ? b * TILE_H : h; put(c, e, r * TILE_H, y1 - r * TILE_H); c = e;
    }
  }
}
