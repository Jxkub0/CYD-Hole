// PC build of the same firmware sources: real DNS + web servers, UI rendered to PNG-ready PPM files.
#include "../src/app.h"
#include "../src/gfx.h"
#include <arpa/inet.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <thread>
#include <time.h>
#include <unistd.h>
int DNS_PORT = 5353, WEB_PORT = 8080; extern int UPSTREAM_PORT; static uint8_t fl[2][SLOT_SIZE]; static uint64_t skew = 86400000ull; static int wst = WS_OK; static uint32_t myip;
uint64_t nowMs() { return skew + std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static long eskew = 0; static bool clockOk = true; uint32_t epochNow() { return clockOk ? time(0) + eskew : 0; } uint32_t rnd() { return random(); }
void platSave() {} uint32_t platIp() { return myip; } uint32_t platGateway() { return inet_addr("127.0.0.1"); }
std::string platMac() { return "AA:BB:CC:00:11:22"; } int platRssi() { return -52; } uint32_t platHeap() { return 118 * 1024; }
void platScan() {} bool platScanDone(std::vector<Net>& o) { o = {{"HomeNetwork", -48, true}, {"HomeNetwork-Guest", -55, false}, {"Upstairs 2.4G", -66, true}, {"Printer-Setup", -72, false}, {"Neighbour", -84, true}, {"Cafe", -88, true}}; return true; }
void platConnect() {} int platWifiState() { return wst; } std::string platPanelName() { return "Type A"; } void platNextPanel() {} void platFwCheck(bool) {} void platFwInstall() { fw.st = FW_LOADING; fw.pct = 63; } void platKeepIp(bool on) { cfg.keepIp = on; } void platRestart() {}
const uint8_t* slotPtr(int s) { return fl[s]; }
bool slotRead(int s, uint32_t o, void* p, uint32_t n) { memcpy(p, fl[s] + o, n); return true; }
bool slotErase(int s, uint32_t o, uint32_t n) { memset(fl[s] + o, 255, n); return true; }
bool slotWrite(int s, uint32_t o, const void* p, uint32_t n) { for (uint32_t i = 0; i < n; i++) fl[s][o + i] &= ((const uint8_t*)p)[i]; return true; }  // NOR semantics
static std::string slurp(const char* f) { std::ifstream i(f, std::ios::binary); return {std::istreambuf_iterator<char>(i), {}}; }
static bool build(const char* f, uint32_t ep) { auto s = slurp(f); auto b = lbNew(); bool ok = true; for (size_t i = 0; i < s.size() && ok; i += 1000) ok = lbFeed(b, s.data() + i, std::min<size_t>(1000, s.size() - i)); ok = ok && lbCommit(b, ep); lbFree(b); return ok; }
void platUpdateLists() { upd.msg = build("/tmp/list.txt", time(0)) ? "Updated" : "Failed"; dnsFlushCache(); }
// Same drawing path as the device: only changes are sent to a screen that remembers the rest, then compared with a full redraw.
static uint16_t scr[320 * 240]; static bool fresh_ = true; static long bad = 0;
static void push(int x, int y, int w, int h, const uint16_t* p) { if (x < 0 || y < 0 || x + w > SW || y + h > SH || (x & 1)) { bad++; return; } for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { uint16_t v = *p++; scr[(y + j) * SW + x + i] = v << 8 | v >> 8; } }
static GfxStat flush(bool all) { static uint32_t a[STRIP_PX / 2], b[STRIP_PX / 2]; static const GfxOut o = {push, []() {}}; gFlush(o, (uint16_t*)a, (uint16_t*)b, all ? G_ALL : 0); if (gStat.overflow) bad++; return gStat; }
static GfxStat frame() { uiFrame(); uiDraw(); GfxStat s = flush(fresh_); fresh_ = false; return s; }
static void verify() { static uint16_t k[320 * 240]; memcpy(k, scr, sizeof k); flush(true); if (memcmp(k, scr, SW * SH * 2)) { bad++; std::cerr << "partial update differs from full redraw\n"; } }
void platDisplay() { SW = cfg.rot < ROT_PORT ? 320 : 240; SH = 560 - SW; fresh_ = true; }
static bool link_ = false; void platSpeed(bool f) { link_ = f; fresh_ = true; }
int platFps() { return 60; }
static void shot(const std::string& f) {
  frame(); verify();
  std::ofstream o(f, std::ios::binary); o << "P6 " << SW << " " << SH << " 255\n"; for (int i = 0; i < SW * SH; i++) { uint16_t p = scr[i]; char c[3] = {(char)((p >> 11) * 255 / 31), (char)((p >> 5 & 63) * 255 / 63), (char)((p & 31) * 255 / 31)}; o.write(c, 3); }
}
int main(int c, char** v) {
  myip = inet_addr("192.168.1.53"); cfg.fast = 1; cfg.webpw = "k7m2p9xq"; cfg.lists = {DEFAULT_LIST}; blInit();
  if (c == 5 && !strcmp(v[1], "image")) {                    // sim image hosts.txt epoch out.bin : make the preloaded flash slot
    if (!build(v[2], atoi(v[3]))) return 1; std::ofstream(v[4], std::ios::binary).write((char*)fl[0], 4096 + blCount() * 5); printf("%u domains\n", blCount()); return 0; }
  if (c > 1) build(v[1], 1798668811);
  UPSTREAM_PORT = 5300; cfg.upstream = UP_ROUTER; std::thread(dnsLoop).detach(); std::thread(dnsTcpLoop).detach();
#ifdef WEB
  std::thread(webLoop).detach();
#endif
  std::string l;                                             // script on stdin
  while (std::getline(std::cin, l)) {
    std::istringstream s(l); std::string k; s >> k;
    if (k == "shot") { std::string f; s >> f; shot(f); }
    else if (k == "tap") { int x, y; s >> x >> y; frame(); uiTouch(true, x, y); frame(); uiTouch(false, x, y); frame(); verify(); }
    else if (k == "drag") { int x, y, z; s >> x >> y >> z; frame(); uiTouch(true, x, y); for (int i = 0; i < 3; i++) uiTouch(true, x, z); frame(); uiTouch(false, x, z); frame(); verify(); }
    else if (k == "press") { int x, y; s >> x >> y; uiTouch(true, x, y); } else if (k == "wifi") s >> wst; else if (k == "start") uiStart();
    else if (k == "cal") { int a, x, y; s >> a >> x >> y; for (int i = 0; i < 12; i++) uiCalSample(true, x, y); if (a) uiCalSample(false, 0, 0); }
    else if (k == "hascal") cfg.hasCal = true; else if (k == "calidle") uiCalSample(false, 0, 0); else if (k == "map") { int x, y, a = -1, b = -1; s >> x >> y; uiMapTouch(x, y, a, b); std::cout << a << " " << b << " " << uiCalibrating() << " "; }
    else if (k == "manifest") { std::string m; std::getline(s, m); for (char& c : m) if (c == '|') c = '\n'; std::cout << fwParse(m.substr(1), false) << " "; }
    else if (k == "fw") { fwTick(); std::cout << fw.st << " " << fw.msg << " "; } else if (k == "fwidle") fw.st = FW_IDLE; else if (k == "tried") s >> cfg.fwTried; else if (k == "rot") { int r; s >> r; cfg.rot = r; platDisplay(); }
    else if (k == "fast") { int f; s >> f; cfg.fast = f; } else if (k == "link") { frame(); verify(); std::cout << link_ << " " << (int)cfg.fast << " " << bad << " "; }
    else if (k == "save") std::cout << statSave() << " "; else if (k == "clock") s >> clockOk; else if (k == "off") { int m; s >> m; eskew += m * 60; } else if (k == "load") statLoad(); else if (k == "clear") statClear(); else if (k == "flip") fl[s >> std::ws ? std::stoi(l.substr(5)) >> 20 : 0][std::stoi(l.substr(5)) & 0xFFFFF] ^= 1;
    else if (k == "cfg") std::cout << (int)cfg.theme << " " << (int)cfg.font << " " << (int)cfg.colour << " "; else if (k == "look") { int a, b; s >> a >> b; cfg.theme = a; cfg.font = b; }
    else if (k == "stats") { Totals t = statTotals(); static Buck b[NBUCK]; statBuckets(b); std::vector<LogE> g; statLog(g, false); std::vector<TopE> p; statTop(p, true, 3); std::vector<CliE> c; statClients(c, 9); std::cout << t.total << " " << t.blocked << " " << t.cached << " log " << g.size() << " " << (g.empty() ? 0 : (long)epochNow() - (long)g.back().sec) << " " << (g.empty() ? 0 : (long)epochNow() - (long)g[0].sec) << " top " << (p.empty() ? "-" : p[0].dom) << " " << (p.empty() ? 0 : p[0].count) << " cli " << c.size() << " at"; for (int i = 0; i < NBUCK; i++) if (b[i].total) std::cout << " " << NBUCK - 1 - i << ":" << b[i].total; std::cout << " "; }
    else if (k == "frame") frame(); else if (k == "inlist") std::cout << cfg.allow.size() << " " << cfg.deny.size() << " "; else if (k == "page") { frame(); verify(); std::cout << cfg.rot << " " << fw.st << " " << bad << " "; }
    else if (k == "jitter") { int x, y; s >> x >> y; frame(); uiTouch(true, x, y); for (int i = 0; i < 8; i++) { uiTouch(true, x + (i % 3 - 1) * 9, y + (i % 2 ? 9 : -9)); frame(); } uiTouch(false, x, y); frame(); }
    else if (k == "flick") {   // flick x y0 speed(px/frame) : finger for 10 frames, then coasting. Prints what each frame costs.
      int x, y, v; s >> x >> y >> v; frame(); int n = 0; double worst = 0, sum = 0, mhz = 40;
      auto cost = [&](GfxStat g) { double ms = (g.px * 16 / mhz + g.windows * 12) / 1000; if (g.px) { sum += ms; n++; worst = std::max(worst, ms); } verify(); };
      uiTouch(true, x, y); for (int i = 1; i <= 10; i++) { skew += 17; uiTouch(true, x, y - i * v); cost(frame()); } uiTouch(false, x, y - 10 * v); while (uiTick(16.7f)) { skew += 17; cost(frame()); }
      printf("flick: %d moving frames, sending takes %.1f ms on average, %.1f worst; ops %u text %u bad %ld\n", n, n ? sum / n : 0, worst, gStat.ops, gStat.text, bad); fflush(stdout); } else if (k == "calboot") s >> cfg.calBoot;
    else if (k == "ssid") { cfg.ssid.clear(); s >> cfg.ssid; }
    else if (k == "up") { int u; s >> u; cfg.upstream = u; }
    else if (k == "skip") { int m; s >> m; skew += m * 60000ull; }
    else if (k == "q") { std::string d, ip; int t, st, n; s >> d >> t >> ip >> st >> n; while (n--) statAdd(d.c_str(), t, inet_addr(ip.c_str()), (St)st); }
    else if (k == "sleep") { int m; s >> m; usleep(m * 1000); }
    std::cout << "ok" << std::endl;
  }
}
