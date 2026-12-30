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
uint32_t epochNow() { return time(0); } uint32_t rnd() { return random(); }
void platSave() {} uint32_t platIp() { return myip; } uint32_t platGateway() { return inet_addr("127.0.0.1"); }
std::string platMac() { return "AA:BB:CC:00:11:22"; } int platRssi() { return -52; } uint32_t platHeap() { return 118 * 1024; }
void platScan() {} bool platScanDone(std::vector<Net>& o) { o = {{"HomeNetwork", -48, true}, {"HomeNetwork-Guest", -55, false}, {"Upstairs 2.4G", -66, true}, {"Printer-Setup", -72, false}, {"Neighbour", -84, true}, {"Cafe", -88, true}}; return true; }
void platConnect() {} int platWifiState() { return wst; } void platDisplay() {} std::string platPanelName() { return "Type A"; } void platNextPanel() {} void platFwCheck(bool) {} void platFwInstall() { fw.st = FW_LOADING; fw.pct = 63; } void platKeepIp(bool on) { cfg.keepIp = on; } void platRestart() {}
const uint8_t* slotPtr(int s) { return fl[s]; }
bool slotErase(int s, uint32_t o, uint32_t n) { memset(fl[s] + o, 255, n); return true; }
bool slotWrite(int s, uint32_t o, const void* p, uint32_t n) { for (uint32_t i = 0; i < n; i++) fl[s][o + i] &= ((const uint8_t*)p)[i]; return true; }  // NOR semantics
static std::string slurp(const char* f) { std::ifstream i(f, std::ios::binary); return {std::istreambuf_iterator<char>(i), {}}; }
static bool build(const char* f, uint32_t ep) { auto s = slurp(f); auto b = lbNew(); bool ok = true; for (size_t i = 0; i < s.size() && ok; i += 1000) ok = lbFeed(b, s.data() + i, std::min<size_t>(1000, s.size() - i)); ok = ok && lbCommit(b, ep); lbFree(b); return ok; }
void platUpdateLists() { upd.msg = build("/tmp/list.txt", time(0)) ? "Updated" : "Failed"; dnsFlushCache(); }
static void shot(const std::string& f) {
  static uint16_t full[SW * SH]; uiFrame();
  for (int y = 0; y < SH; y += 30) { gx.buf = full + y * SW; gx.oy = y; gx.h = 30; uiDraw(); }   // same strips as the device
  std::ofstream o(f, std::ios::binary); o << "P6 320 240 255\n"; for (uint16_t p : full) { char c[3] = {(char)((p >> 11) * 255 / 31), (char)((p >> 5 & 63) * 255 / 63), (char)((p & 31) * 255 / 31)}; o.write(c, 3); }
}
int main(int c, char** v) {
  myip = inet_addr("192.168.1.53"); cfg.webpw = "k7m2p9xq"; cfg.lists = {DEFAULT_LIST}; blInit();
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
    else if (k == "tap") { int x, y; s >> x >> y; uiFrame(); gx.oy = 0; gx.h = 1; static uint16_t b[SW]; gx.buf = b; uiDraw(); uiTouch(true, x, y); uiTouch(false, x, y); }
    else if (k == "drag") { int x, y, z; s >> x >> y >> z; uiFrame(); uiDraw(); uiTouch(true, x, y); uiTouch(true, x, z); uiTouch(false, x, z); }
    else if (k == "press") { int x, y; s >> x >> y; uiTouch(true, x, y); } else if (k == "wifi") s >> wst; else if (k == "start") uiStart();
    else if (k == "cal") { int a, x, y; s >> a >> x >> y; for (int i = 0; i < 12; i++) uiCalSample(true, x, y); if (a) uiCalSample(false, 0, 0); }
    else if (k == "hascal") cfg.hasCal = true; else if (k == "calidle") uiCalSample(false, 0, 0); else if (k == "map") { int x, y, a = -1, b = -1; s >> x >> y; uiMapTouch(x, y, a, b); std::cout << a << " " << b << " " << uiCalibrating() << " "; }
    else if (k == "manifest") { std::string m; std::getline(s, m); for (char& c : m) if (c == '|') c = '\n'; std::cout << fwParse(m.substr(1), false) << " "; }
    else if (k == "fw") { fwTick(); std::cout << fw.st << " " << fw.msg << " "; } else if (k == "fwidle") fw.st = FW_IDLE; else if (k == "tried") s >> cfg.fwTried; else if (k == "flip") cfg.flip = !cfg.flip; else if (k == "calboot") s >> cfg.calBoot;
    else if (k == "ssid") { cfg.ssid.clear(); s >> cfg.ssid; }
    else if (k == "up") { int u; s >> u; cfg.upstream = u; }
    else if (k == "skip") { int m; s >> m; skew += m * 60000ull; }
    else if (k == "q") { std::string d, ip; int t, st, n; s >> d >> t >> ip >> st >> n; while (n--) statAdd(d.c_str(), t, inet_addr(ip.c_str()), (St)st); }
    else if (k == "sleep") { int m; s >> m; usleep(m * 1000); }
    std::cout << "ok" << std::endl;
  }
}
