// Blocklist = 40-bit domain hashes in flash, stored as a few sorted runs so a new list can be built on-device
// with ~40 KB RAM. Two slots: the new list goes to the idle slot and its header is written last, so losing
// power mid-update leaves the old list working.
#include "app.h"
#include <algorithm>
#include <atomic>
#include <ctype.h>
#include <stdlib.h>
struct H5 { uint8_t b[5]; bool operator<(const H5& o) const { return memcmp(b, o.b, 5) < 0; } bool operator==(const H5& o) const { return !memcmp(b, o.b, 5); } };
const uint32_t MAGIC = 0x31485943, MAXRUN = 200, DATA = 4096, CAP = (SLOT_SIZE - STAT_AREA - DATA) / 5, OLDCAP = (SLOT_SIZE - DATA) / 5;   // OLDCAP: lists written before 1.4.0 may be longer
struct Hdr { uint32_t magic, seq, count, nruns, wild, built, ends[MAXRUN], crc; };
static std::atomic<int> active{-1};
static uint32_t sum(const Hdr& h) { uint32_t x = 2166136261u; auto p = (const uint8_t*)&h; for (size_t i = 0; i < offsetof(Hdr, crc); i++) x = (x ^ p[i]) * 16777619u; return x; }
static H5 hashDom(const char* s, size_t n, bool wild) {
  uint64_t h = 14695981039346656037ull; auto f = [&](uint8_t c) { h = (h ^ c) * 1099511628211ull; };
  if (wild) { f('*'); f('.'); }
  for (size_t i = 0; i < n; i++) f(s[i]);
  h ^= h >> 33; h *= 0xff51afd7ed558ccdull; h ^= h >> 33; h *= 0xc4ceb9fe1a85ec53ull; h ^= h >> 33;
  H5 r; for (int i = 0; i < 5; i++) r.b[i] = h >> (56 - 8 * i); return r;
}
static bool find(const uint8_t* slot, const uint32_t* ends, uint32_t nruns, const H5& k) {
  const H5* d = (const H5*)(slot + DATA); uint32_t s = 0;
  for (uint32_t r = 0; r < nruns; r++) { if (std::binary_search(d + s, d + ends[r], k)) return true; s = ends[r]; }
  return false;
}
static const Hdr* hdr(int s) { return (const Hdr*)slotPtr(s); }
static bool valid(int s) { auto h = hdr(s); return h->magic == MAGIC && h->nruns <= MAXRUN && h->count <= OLDCAP && h->crc == sum(*h); }
void blInit() { int a = -1; for (int s = 0; s < 2; s++) if (valid(s) && (a < 0 || hdr(s)->seq > hdr(a)->seq)) a = s; active = a; }
uint32_t blCount() { int a = active; return a < 0 ? 0 : hdr(a)->count; }
uint32_t blEnd(int s) { return valid(s) ? DATA + hdr(s)->count * 5 : 0; }
uint32_t blBuilt() { int a = active; return a < 0 ? 0 : hdr(a)->built; }
bool blHas(const char* dom) {
  int a = active; if (a < 0) return false; auto h = hdr(a); size_t n = strlen(dom);
  if (find(slotPtr(a), h->ends, h->nruns, hashDom(dom, n, false))) return true;
  if (h->wild) for (const char* p = dom; p; ) {
    if (find(slotPtr(a), h->ends, h->nruns, hashDom(p, strlen(p), true))) return true;
    p = strchr(p, '.'); if (p) p++;
  }
  return false;
}
struct ListBuilder { Hdr h; H5* run; uint32_t cap, n; int slot; uint32_t erased; char line[300]; uint32_t ll; bool skip, bad; };
ListBuilder* lbNew() {
  auto b = (ListBuilder*)calloc(1, sizeof(ListBuilder)); if (!b) return nullptr;
  uint32_t fr = platHeap();              // leave room for the HTTPS connection
  for (b->cap = fr > 125000 ? 8192 : fr > 100000 ? 4096 : 2048; b->cap >= 2048 && !(b->run = (H5*)malloc(b->cap * 5)); b->cap /= 2) {}
  if (!b->run) { free(b); return nullptr; }
  int a = active; b->slot = a == 0 ? 1 : 0; b->h.magic = MAGIC; b->h.seq = a < 0 ? 1 : hdr(a)->seq + 1;
  if (!slotErase(b->slot, 0, DATA)) b->bad = true;
  b->erased = DATA; return b;
}
void lbFree(ListBuilder* b) { if (b) { free(b->run); free(b); } }
uint32_t lbCount(ListBuilder* b) { return b->h.count + b->n; }
static bool flush(ListBuilder* b) {
  if (!b->n) return true;
  std::sort(b->run, b->run + b->n); uint32_t n = std::unique(b->run, b->run + b->n) - b->run, k = 0;
  for (uint32_t i = 0; i < n; i++) if (!find(slotPtr(b->slot), b->h.ends, b->h.nruns, b->run[i])) b->run[k++] = b->run[i];
  b->n = 0; if (!k) return true;
  if (b->h.nruns >= MAXRUN || b->h.count + k > CAP) return false;
  uint32_t off = DATA + b->h.count * 5, end = off + k * 5;
  while (b->erased < end) { if (!slotErase(b->slot, b->erased, 4096)) return false; b->erased += 4096; }
  if (!slotWrite(b->slot, off, b->run, k * 5)) return false;
  b->h.count += k; b->h.ends[b->h.nruns++] = b->h.count; return true;
}
static bool add(ListBuilder* b, const char* s, size_t n, bool wild) {
  if (n > 2 && s[0] == '*' && s[1] == '.') { s += 2; n -= 2; wild = true; }
  if (n < 3 || n > 253) return true;
  bool dot = false, alpha = false; char t[254];
  for (size_t i = 0; i < n; i++) {
    char c = tolower((uint8_t)s[i]); if (!isalnum((uint8_t)c) && c != '-' && c != '_' && c != '.') return true;
    if (c == '.') { dot = true; alpha = false; } else if (isalpha((uint8_t)c)) alpha = true;
    t[i] = c;
  }
  if (!dot || !alpha || t[0] == '.') return true;   // no dot, or an IP address
  if (wild) b->h.wild = 1;
  b->run[b->n++] = hashDom(t, n, wild);
  return b->n < b->cap || flush(b);
}
// Accepts hosts files, plain domain lists, "*.domain" and AdBlock-style "||domain^" lines.
static bool line(ListBuilder* b) {
  char* p = b->line; p[b->ll] = 0; b->ll = 0;
  if (char* c = strchr(p, '#')) { if (c > p && !isspace((uint8_t)c[-1])) return true; *c = 0; }
  while (isspace((uint8_t)*p)) p++;
  char* e = p + strlen(p); while (e > p && isspace((uint8_t)e[-1])) *--e = 0;
  if (!*p || *p == '!' || *p == '[' || *p == '@') return true;
  if (p[0] == '|' && p[1] == '|') { if (e[-1] != '^') return true; return add(b, p + 2, e - p - 3, true); }
  char* s = p; while (*s && !isspace((uint8_t)*s)) s++;
  if (!*s) return add(b, p, s - p, false);
  *s++ = 0; if (strcmp(p, "0.0.0.0") && strcmp(p, "127.0.0.1") && strcmp(p, "::") && strcmp(p, "::1")) return true;
  while (*s) {
    while (isspace((uint8_t)*s)) s++;
    char* q = s; while (*s && !isspace((uint8_t)*s)) s++;
    if (s > q && !add(b, q, s - q, false)) return false;
  }
  return true;
}
bool lbFeed(ListBuilder* b, const char* p, size_t n) {
  for (size_t i = 0; i < n && !b->bad; i++) {
    if (p[i] == '\n') { if (!b->skip) { if (!line(b)) b->bad = true; } b->skip = false; b->ll = 0; }
    else if (b->ll < sizeof b->line - 1) b->line[b->ll++] = p[i]; else b->skip = true;
  }
  return !b->bad;
}
void lbLineBreak(ListBuilder* b) { lbFeed(b, "\n", 1); }
bool lbCommit(ListBuilder* b, uint32_t epoch) {
  lbLineBreak(b); if (b->bad || !flush(b) || !b->h.count) return false;
  b->h.built = epoch; b->h.crc = sum(b->h);
  if (!slotWrite(b->slot, 0, &b->h, sizeof b->h) || !valid(b->slot)) return false;
  active = b->slot; return true;
}
