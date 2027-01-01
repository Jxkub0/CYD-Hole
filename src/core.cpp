#include "app.h"
#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
Config cfg; std::recursive_mutex G; UpdState upd; FwState fw;
int verCmp(const char* a, const char* b) {
  int x[3] = {0}, y[3] = {0}; sscanf(a, "%d.%d.%d", x, x + 1, x + 2); sscanf(b, "%d.%d.%d", y, y + 1, y + 2);
  for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
  return 0;
}
bool fwParse(const std::string& m, bool manual) {
  std::vector<std::string> l(1); for (char c : m) { if (c == '\n') { if (l.size() == 5) break; l.emplace_back(); } else if (c != '\r') l.back() += c; }
  // The state is read without the lock elsewhere, so it changes once, when everything else is in place.
  Lock k(G); struct Done { int st = FW_IDLE; ~Done() { fw.st = st; } } done; fw.msg = "Bad update file"; int a, b, c; char x;
  if (l.size() < 4 || sscanf(l[0].c_str(), "%d.%d.%d%c", &a, &b, &c, &x) != 3 || l[0].size() > 12 || l[3].size() != 64) return false;
  for (char ch : l[1]) if (!isalnum((uint8_t)ch) && !strchr(".-_", ch)) return false;
  for (char& ch : l[3]) { if (!isxdigit((uint8_t)ch)) return false; ch = tolower((uint8_t)ch); }
  uint32_t size = strtoul(l[2].c_str(), 0, 10); if (l[1].empty() || size < 100000 || size > 0x160000) return false;
  if (verCmp(l[0].c_str(), FW_VERSION) <= 0) { fw.msg = "Up to date"; return false; }
  // An update that was installed but rolled back must not reinstall itself in a loop.
  if (!manual && cfg.fwTried == l[0]) { fw.msg = l[0] + " failed"; return false; }
  if (!manual && nowMs() < fw.snooze && fw.ver == l[0]) { fw.msg = l[0] + " ready"; return false; }
  fw.ver = l[0]; fw.file = l[1]; fw.size = size; fw.sha = l[3]; fw.notes = l.size() > 4 ? l[4].substr(0, 90) : ""; fw.msg = l[0] + " ready";
  fw.deadline = nowMs() + FW_WAIT * 1000ull; done.st = FW_OFFER; return true;
}
void fwTick() { bool go; { Lock l(G); go = fw.st == FW_OFFER && nowMs() >= fw.deadline; } if (go) platFwInstall(); }
const Upstream UPSTREAMS[UP_N] = {{"Cloudflare",{1,1,1,1},{1,0,0,1}},{"Quad9",{9,9,9,9},{149,112,112,112}},
  {"Google",{8,8,8,8},{8,8,4,4}},{"Router",{0},{0}},{"Custom",{0},{0}}};
uint32_t upstreamIp(bool sec) {
  if (cfg.upstream == UP_ROUTER) return platGateway();
  if (cfg.upstream >= UP_CUSTOM) return cfg.custom;
  uint32_t v; memcpy(&v, sec ? UPSTREAMS[cfg.upstream].b : UPSTREAMS[cfg.upstream].a, 4); return v;
}
bool cleanDomain(std::string& d) {
  std::string o; for (char c : d) if (!isspace((uint8_t)c)) o += tolower((uint8_t)c);
  while (!o.empty() && o.back() == '.') o.pop_back();
  if (o.compare(0, 2, "*.") == 0) o = o.substr(2);
  if (o.size() < 1 || o.size() > 120 || o[0] == '.' || o.find("..") != o.npos) return false;
  for (char c : o) if (!isalnum((uint8_t)c) && c != '-' && c != '_' && c != '.') return false;
  d = o; return true;
}
bool listAdd(std::vector<std::string>& l, const std::string& d) {
  size_t total = 0; for (auto& x : l) { if (x == d) return true; total += x.size() + 1; }
  if (total + d.size() > 2000) return false;   // one NVS string
  l.push_back(d); return true;
}
bool listDel(std::vector<std::string>& l, const std::string& d) {
  auto i = std::find(l.begin(), l.end(), d); if (i == l.end()) return false; l.erase(i); return true;
}
std::string ipStr(uint32_t ip) { uint8_t b[4]; memcpy(b, &ip, 4); char t[20]; snprintf(t, 20, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]); return t; }
std::string commas(uint32_t v) { std::string s = std::to_string(v); for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, ","); return s; }
bool isPrivateIp(uint32_t ip) {
  uint8_t b[4]; memcpy(b, &ip, 4);
  return b[0] == 10 || b[0] == 127 || (b[0] == 192 && b[1] == 168) || (b[0] == 172 && (b[1] & 0xF0) == 16) ||
         (b[0] == 169 && b[1] == 254) || (b[0] == 100 && (b[1] & 0xC0) == 64);
}
// ---- blocking switch
static bool off_ = false; static uint64_t offUntil = 0;
int blockingLeft() {
  Lock l(G); if (!off_) return 0; if (!offUntil) return -1;
  uint64_t n = nowMs(); if (n >= offUntil) { off_ = false; return 0; }
  return (int)((offUntil - n + 999) / 1000);
}
bool blockingOn() { return blockingLeft() == 0; }
void blockingDisable(int s) { Lock l(G); off_ = true; offUntil = s ? nowMs() + s * 1000ull : 0; }
void blockingEnable() { Lock l(G); off_ = false; }
// ---- stats
// Times are epoch seconds. Until the clock is set they simply continue from the last saved moment, and clockSync() corrects them.
static struct Stats { LogE lg[NLOG]; TopE topB[NTOP], topA[NTOP]; CliE cli[NCLI]; struct Bk { uint16_t t, b, c; } bk[NBUCK]; uint32_t seq, curB; } Z;
static auto &lg = Z.lg; static auto &topB = Z.topB, &topA = Z.topA; static auto &cli = Z.cli; static auto &bk = Z.bk; static uint32_t &seq_ = Z.seq, &curB = Z.curB;
static uint32_t clkOff = 0, bootSeq = 0, bootB = 0; static Stats::Bk bootBk; static bool synced = false;
static uint32_t upSec() { return nowMs() / 1000; }
static void clockSync() {      // what came in since the start moves to the real time, what was loaded stays where it is
  uint32_t ep = epochNow(); if (!ep) return;
  if (synced) { int d = ep - upSec() - clkOff; if (abs(d) > 1 && abs(d) < 30) clkOff += d; return; }   // follow the clock as it drifts
  uint32_t was = upSec() + clkOff, d = ep - was; synced = true; clkOff += d;
  for (auto& e : lg) if (e.seq > bootSeq) e.sec += d;
  static Stats::Bk o[NBUCK]; memcpy(o, bk, sizeof o); memset(bk, 0, sizeof bk); uint32_t n = ep / 600;
  auto put = [&](uint32_t b, const Stats::Bk& v) { if (b <= n && n - b < (uint32_t)NBUCK) { auto& x = bk[b % NBUCK]; x.t += v.t; x.b += v.b; x.c += v.c; } };
  for (uint32_t k = 0; k < (uint32_t)NBUCK && k <= curB; k++) {
    uint32_t b = curB - k; Stats::Bk v = o[b % NBUCK];
    if (b == bootB) { put(b, bootBk); v.t -= bootBk.t; v.b -= bootBk.b; v.c -= bootBk.c; }
    put(b >= bootB ? (uint32_t)((b * 600 + was % 600 + d) / 600) : b, v);
  }
  curB = n;
}
static void roll() {
  clockSync(); uint32_t n = (upSec() + clkOff) / 600; if (n == curB) return;
  if (n < curB && curB - n < 3) return;      // the clock was set back a little
  if (n - curB >= (uint32_t)NBUCK) memset(bk, 0, sizeof bk);
  else while (curB != n) { curB++; memset(&bk[curB % NBUCK], 0, sizeof bk[0]); }
  curB = n;
}
// Saved copies take turns through the reserved ends of both blocklist slots, which spreads the wear. The header goes last, so
// losing power while saving leaves the copy before it. "key" ties them to this installation.
struct SHdr { uint32_t magic, size, n, key, t, crc; };
static const uint32_t SMAGIC = 0x31535943, COPY = 0x4000, SDATA = 64, PER = STAT_AREA / COPY, COPIES = PER * 2; static_assert(sizeof(Stats) + SDATA <= COPY, "stats too big");
static uint32_t saveN = 0, savedSeq = 0;
static uint32_t fnv(uint32_t h, const void* p, size_t n) { auto b = (const uint8_t*)p; while (n--) h = (h ^ *b++) * 16777619u; return h; }
static uint32_t skey() { return fnv(2166136261u, cfg.webpw.data(), cfg.webpw.size()); }
static uint32_t cOff(uint32_t i) { return SLOT_SIZE - STAT_AREA + i % PER * COPY; }
static bool cFree(uint32_t i) { return blEnd(i / PER) <= SLOT_SIZE - STAT_AREA; }
static uint32_t hsum(const SHdr& h, uint32_t c) { return fnv(c, &h, offsetof(SHdr, crc)); }
void statLoad() {
  Lock l(G); memset(&Z, 0, sizeof Z); clkOff = bootSeq = bootB = saveN = savedSeq = 0; bootBk = {}; synced = false; SHdr best = {}; static uint8_t b[512];
  for (uint32_t i = 0; i < COPIES; i++) {    // read directly: the mapped view of the slots can lag behind what was written
    SHdr h; int s = i / PER; if (!cFree(i) || !slotRead(s, cOff(i), &h, sizeof h) || h.magic != SMAGIC || h.size != sizeof Z || h.key != skey() || h.n % COPIES != i || h.n <= best.n) continue;
    uint32_t c = 2166136261u; bool ok = true; for (uint32_t k = 0; ok && k < sizeof Z; k += sizeof b) { uint32_t n = std::min<uint32_t>(sizeof b, sizeof Z - k); ok = slotRead(s, cOff(i) + SDATA + k, b, n); c = fnv(c, b, n); }
    if (ok && h.crc == hsum(h, c)) best = h;
  }
  uint32_t i = best.n % COPIES; if (!best.n || !slotRead(i / PER, cOff(i) + SDATA, &Z, sizeof Z)) { memset(&Z, 0, sizeof Z); curB = bootB = upSec() / 600; return; }
  saveN = best.n; clkOff = best.t - upSec(); savedSeq = bootSeq = seq_; bootB = curB; bootBk = bk[curB % NBUCK];
}
bool statSave() {
  static std::mutex one; std::lock_guard<std::mutex> o(one); static uint8_t b[512]; SHdr h = {SMAGIC, sizeof Z, 0, 0, 0, 0}; uint32_t sq;
  { Lock l(G); if (seq_ == savedSeq) return false; roll(); sq = seq_; h.key = skey(); h.n = saveN + 1; }   // the number also picks the place
  for (uint32_t k = 0; !cFree(h.n % COPIES); h.n++) if (k++ >= COPIES) return false;
  uint32_t i = h.n % COPIES; int s = i / PER; uint32_t at = cOff(i), c = 2166136261u; for (uint32_t k = 0; k < COPY; k += 4096) if (!slotErase(s, at + k, 4096)) return false;
  for (uint32_t k = 0; k < sizeof Z; k += sizeof b) {      // in pieces, so DNS never waits for the flash
    uint32_t n = std::min<uint32_t>(sizeof b, sizeof Z - k); { Lock l(G); memcpy(b, (uint8_t*)&Z + k, n); h.t = upSec() + clkOff; }
    c = fnv(c, b, n); if (!slotWrite(s, at + SDATA + k, b, n)) return false;
  }
  h.crc = hsum(h, c); if (!slotWrite(s, at, &h, sizeof h)) return false;
  Lock l(G); saveN = h.n; savedSeq = sq; return true;
}
void statClear() {
  { Lock l(G); roll(); uint32_t c = curB, s = seq_; memset(&Z, 0, sizeof Z); curB = c; seq_ = savedSeq = bootSeq = s; bootB = c; bootBk = {}; }   // numbering goes on: DNS answers may still be under way
  for (uint32_t i = 0; i < COPIES; i++) if (cFree(i)) for (uint32_t k = 0; k < COPY; k += 4096) slotErase(i / PER, cOff(i) + k, 4096);
}
static void inc(uint16_t& v) { if (v != 0xFFFF) v++; }
static void cpDom(char* d, const char* s) {
  size_t n = strlen(s); if (n < (size_t)DOMSZ) memcpy(d, s, n + 1);
  else { memcpy(d, s, DOMSZ - 1); d[DOMSZ - 1] = 0; }
}
// Space-saving heavy hitters: fixed memory; "count - err" is a guaranteed lower bound.
static void topAdd(TopE* t, const char* dom) {
  uint32_t h = 2166136261u; for (const char* p = dom; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
  int m = 0;
  for (int i = 0; i < NTOP; i++) {
    if (t[i].count && t[i].h == h && !strncmp(t[i].dom, dom, DOMSZ - 1)) { t[i].count++; return; }
    if (t[i].count < t[m].count) m = i;
  }
  t[m].h = h; t[m].err = t[m].count; t[m].count++; cpDom(t[m].dom, dom);
}
uint32_t statAdd(const char* dom, uint16_t type, uint32_t client, St st) {
  Lock l(G); roll(); auto& b = bk[curB % NBUCK]; bool bl = stBlocked(st);
  inc(b.t); if (bl) inc(b.b); if (st == ST_CACHE) inc(b.c);
  LogE& e = lg[++seq_ % NLOG]; e.seq = seq_; e.sec = upSec() + clkOff; e.client = client; e.type = type; e.st = st; cpDom(e.dom, dom);
  topAdd(bl ? topB : topA, dom);
  int m = 0;
  for (int i = 0; i < NCLI; i++) {
    if (cli[i].count && cli[i].ip == client) { m = i; break; }
    if (cli[i].count < cli[m].count) m = i;
  }
  if (cli[m].ip != client) cli[m] = {client, 0, 0};
  cli[m].count++; cli[m].blocked += bl;
  return seq_;
}
void statCnameBlocked(uint32_t s, const char* dom) {
  Lock l(G); LogE& e = lg[s % NLOG]; if (e.seq == s) e.st = ST_CNAME;
  roll(); inc(bk[curB % NBUCK].b); topAdd(topB, dom);
}
Totals statTotals() { Lock l(G); roll(); Totals t = {0, 0, 0}; for (auto& b : bk) { t.total += b.t; t.blocked += b.b; t.cached += b.c; } if (t.blocked > t.total) t.blocked = t.total; return t; }
void statBuckets(Buck* o) { Lock l(G); roll(); for (int i = 0; i < NBUCK; i++) { auto& b = bk[(curB + 1 + i) % NBUCK]; o[i] = {b.t, std::min(b.b, b.t)}; } }
void statLog(std::vector<LogE>& o, bool bo) {
  Lock l(G); o.clear();
  for (uint32_t i = 0; i < (uint32_t)NLOG && i < seq_; i++) { LogE& e = lg[(seq_ - i) % NLOG]; if (!e.seq) break; if (!bo || stBlocked(e.st)) o.push_back(e); }
}
void statTop(std::vector<TopE>& o, bool b, size_t n) {
  Lock l(G); TopE* t = b ? topB : topA; uint8_t ix[NTOP]; int c = 0;
  for (int i = 0; i < NTOP; i++) if (t[i].count) ix[c++] = i;
  std::sort(ix, ix + c, [&](int x, int y) { return t[x].count - t[x].err > t[y].count - t[y].err; });
  o.clear(); for (int i = 0; i < c && o.size() < n; i++) { TopE e = t[ix[i]]; e.count -= e.err; o.push_back(e); }
}
void statClients(std::vector<CliE>& o, size_t n) {
  Lock l(G); o.clear(); for (auto& c : cli) if (c.count) o.push_back(c);
  std::sort(o.begin(), o.end(), [](const CliE& a, const CliE& b) { return a.count > b.count; }); if (o.size() > n) o.resize(n);
}
const char* stName(uint8_t s) { static const char* n[] = {"Forwarded", "Cached", "Blocked (list)", "Blocked (yours)", "Blocked (CNAME)", "Local"}; return n[s]; }
const char* typeName(uint16_t t, char* tmp) {
  switch (t) { case 1: return "A"; case 28: return "AAAA"; case 65: return "HTTPS"; case 64: return "SVCB"; case 12: return "PTR"; case 15: return "MX";
    case 16: return "TXT"; case 33: return "SRV"; case 5: return "CNAME"; case 6: return "SOA"; case 2: return "NS"; case 255: return "ANY"; }
  sprintf(tmp, "TYPE%u", t); return tmp;
}
std::string clockStr(uint32_t ep, bool secs) {
  if (ep < 1700000000) return "--:--"; uint32_t t = ep + cfg.tzMin * 60; char b[16];   // the clock was not set yet
  if (secs) snprintf(b, 16, "%02u:%02u:%02u", (unsigned)(t / 3600 % 24), (unsigned)(t / 60 % 60), (unsigned)(t % 60));
  else snprintf(b, 16, "%02u:%02u", (unsigned)(t / 3600 % 24), (unsigned)(t / 60 % 60));
  return b;
}
