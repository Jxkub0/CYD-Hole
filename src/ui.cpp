// Pi-hole style touch UI. uiFrame() snapshots data, uiDraw() is called once per strip, taps are resolved
// against the hit boxes recorded while drawing.
#include "app.h"
#include "gfx.h"
#include <algorithm>
#include <stdio.h>
#include <math.h>
#include <time.h>
enum Page { P_DASH, P_LOG, P_TOP, P_BLOCK, P_SET, P_WIFI, P_KEY, P_CONN, P_CAL };
enum Act { A_NONE, A_PAGE, A_LOGF, A_LOGROW, A_TOPTAB, A_TOPROW, A_DLGX, A_DLGALLOW, A_DLGDENY, A_DLGCLEAR, A_OFF, A_ON, A_WIFI, A_UP, A_UPD, A_BRI, A_SLEEP, A_TZM, A_TZP,
  A_FLIP, A_INV, A_CAL, A_BOOT, A_SCAN, A_NET, A_KEY, A_SHIFT, A_SYM, A_BK, A_SHOW, A_JOIN, A_BACK, A_CONNX, A_SWALLOW, A_CALB, A_KEEP, A_FWCHK, A_FWGO, A_FWNO, A_PANEL };
// Navy-based and picked to survive the panel's 16-bit colour: neutral greys turn green/brown there.
const uint32_t BG = 0x081018, PANEL = 0x182439, PANEL2 = 0x31456B, RAIL = 0x000408, HEAD = 0x101829, TXT = 0xFFFFFF, DIM = 0xADC2DE, LINE = 0x31415A,
  CYAN = 0x0875B5, RED = 0xC6303A, AMBER = 0xB56D08, GREEN = 0x088A52, LRED = 0xFF7D7B, LGREEN = 0x42DB8C, LCYAN = 0x5AC7FF;
struct Hit { int16_t x, y, w, h; uint8_t act; int16_t arg; };
static std::vector<Hit> hits; static Page page = P_DASH; static int scroll_ = 0, maxScroll = 0, view0 = 0, view1 = 0;
static bool down_ = false, moved = false; static int tx, ty, lx, ly, scroll0; static int pAct = 0, pArg = 0;
static bool logBlocked = false; static int topTab = 0;
static struct { bool on; std::string dom; uint32_t client, sec; uint16_t type; int st; } dlg;
static struct { Totals t; Buck b[NBUCK]; std::vector<LogE> log; std::vector<TopE> top; std::vector<CliE> cli; int left; int wifi; } S;
static std::vector<Net> nets; static bool scanning = false, shift_ = false, showPw = false; static int sym = 0; static std::string keyNet, keyBuf; static bool keyLock;
static std::string prevSsid, prevPass; static uint64_t armBoot = 0;
static void go(Page p) { page = p; scroll_ = 0; dlg.on = false; }
static void hit(int x, int y, int w, int h, int act, int arg = 0) {
  if (gx.oy) return;                         // record once per frame, on the first strip
  if (y < gx.cy0) { h -= gx.cy0 - y; y = gx.cy0; }
  if (y + h > gx.cy1) h = gx.cy1 - y;
  if (h > 0) hits.push_back({(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint8_t)act, (int16_t)arg});
}
static bool pressed(int act, int arg) { return down_ && !moved && pAct == act && pArg == arg; }
static void button(int x, int y, int w, int h, const char* s, uint32_t c, int act, int arg = 0, const Font& f = F14B) {
  gRound(x, y, w, h, 4, c); if (pressed(act, arg)) gRound(x, y, w, h, 4, 0xFFFFFF, 50);
  gText(x + w / 2, y + h / 2, s, f, TXT, AC, w - 6); hit(x, y, w, h, act, arg);
}
static void firstPage() { if (cfg.ssid.empty()) { go(P_WIFI); platScan(); scanning = true; } else go(P_DASH); }
// ---- touch calibration: four targets, least-squares fit, 20 s without a touch keeps the old calibration
static const int CALP[4][2] = {{24, 24}, {296, 24}, {296, 216}, {24, 216}};
static struct { int n; float rx[4], ry[4]; double sx, sy; int cnt; bool wasDown, bad, boot; uint64_t t; } C;
static void calBegin(bool boot) { go(P_CAL); C = {}; C.boot = boot; C.t = nowMs(); }
void uiCalibrate() { calBegin(false); }
void uiStart() { if (cfg.calBoot) calBegin(true); else firstPage(); }
bool uiCalibrating() { return page == P_CAL; }
static void calEnd() { if (C.boot) firstPage(); else go(P_SET); }
static double det3(double m[3][3]) { return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]); }
static bool calFit() {
  double M[3][3] = {}, B[2][3] = {}; float o[6];
  for (int i = 0; i < 4; i++) {
    double v[3] = {C.rx[i] / 4096., C.ry[i] / 4096., 1}, s[2] = {(double)CALP[i][0], (double)CALP[i][1]}; if (cfg.flip) { s[0] = SW - 1 - s[0]; s[1] = SH - 1 - s[1]; }
    for (int a = 0; a < 3; a++) { for (int b = 0; b < 3; b++) M[a][b] += v[a] * v[b]; for (int k = 0; k < 2; k++) B[k][a] += v[a] * s[k]; }
  }
  double d = det3(M); if (fabs(d) < 1e-3) return false;
  for (int k = 0; k < 2; k++) for (int c = 0; c < 3; c++) { double T[3][3]; memcpy(T, M, sizeof T); for (int r = 0; r < 3; r++) T[r][c] = B[k][r]; o[k * 3 + c] = det3(T) / d; }
  for (int i = 0; i < 4; i++) for (int k = 0; k < 2; k++) {
    double p = o[k * 3] * C.rx[i] / 4096. + o[k * 3 + 1] * C.ry[i] / 4096. + o[k * 3 + 2], s = CALP[i][k]; if (cfg.flip) s = (k ? SH : SW) - 1 - s;
    if (fabs(p - s) > 14) return false;
  }
  memcpy(cfg.cal, o, sizeof o); cfg.hasCal = true; return true;
}
void uiCalSample(bool d, int x, int y) {
  uint64_t n = nowMs(); if (d) { C.t = n; C.cnt++; if (C.cnt > 2) { C.sx += x; C.sy += y; } }   // first samples of a press are noisy
  else if (C.wasDown) {
    int k = C.cnt - 2; if (k >= 3) { C.rx[C.n] = C.sx / k; C.ry[C.n] = C.sy / k; C.n++; C.bad = false; }
    C.cnt = 0; C.sx = C.sy = 0;
    if (C.n == 4) { if (calFit()) { platSave(); calEnd(); } else { C.n = 0; C.bad = true; } }
  } else if (cfg.hasCal && n - C.t > 20000) calEnd();   // without a calibration touch is unusable, so keep asking
  C.wasDown = d;
}
bool uiMapTouch(int rx, int ry, int& x, int& y) {
  if (!cfg.hasCal) return false;
  float a = rx / 4096.f, b = ry / 4096.f; const float* c = cfg.cal; x = lroundf(c[0] * a + c[1] * b + c[2]); y = lroundf(c[3] * a + c[4] * b + c[5]);
  if (cfg.flip) { x = SW - 1 - x; y = SH - 1 - y; }
  x = std::min(std::max(x, 0), SW - 1); y = std::min(std::max(y, 0), SH - 1); return true;
}
static void calPage() {
  gText(160, 76, "Touch calibration", F18B, TXT, AC); gText(160, 102, C.bad ? "Those taps didn't line up. Try again." : "Tap the centre of each target", F14, C.bad ? LRED : DIM, AC);
  char t[48]; sprintf(t, "%d of 4", C.n + 1); gText(160, 132, t, F14B, LCYAN, AC);
  int left = 20 - (int)((nowMs() - C.t) / 1000); sprintf(t, "Skips in %d s if you don't touch it", std::max(left, 0)); gText(160, 162, cfg.hasCal ? t : "Needed once before touch can work", F12, DIM, AC);
  if (C.boot && S.wifi == WS_OK) gText(160, 180, "Ad blocking is already running", F12, DIM, AC);
  if (C.n < 4) { int x = CALP[C.n][0], y = CALP[C.n][1]; uint32_t c = C.wasDown ? LGREEN : LCYAN; gRound(x - 14, y - 14, 29, 29, 14, c); gRound(x - 12, y - 12, 25, 25, 12, BG); gRect(x - 18, y, 37, 1, c); gRect(x, y - 18, 1, 37, c); gRound(x - 3, y - 3, 7, 7, 3, TXT); }
}
void uiFrame() {
  S.left = blockingLeft(); S.wifi = platWifiState(); hits.clear();
  if (page == P_DASH) { S.t = statTotals(); statBuckets(S.b); }
  if (page == P_LOG) statLog(S.log, logBlocked);
  if (page == P_TOP) { if (topTab < 2) statTop(S.top, topTab == 0, 10); else statClients(S.cli, 10); }
  if (scanning && platScanDone(nets)) scanning = false;
  if (page == P_CONN && S.wifi == WS_OK) { platSave(); go(P_DASH); }
}
static void header(const char* title) {
  gRect(44, 0, 276, 28, HEAD); gText(54, 14, title, F14B, TXT);
  std::string t = epochNow() ? clockStr(nowMs() / 1000, false) : ""; gText(312, 14, t.c_str(), F14, DIM, AR);
  int x = 312 - (t.empty() ? 0 : 44);
  gIcon(x - 8, 14, IC_wifi, I12, S.wifi == WS_OK ? DIM : LRED);
  const char* s = S.left ? "Disabled" : "Active"; uint32_t c = S.left ? LRED : LGREEN; int w = gWidth(F12, s);
  gText(x - 24, 14, s, F12, c, AR); gRound(x - 34 - w, 11, 6, 6, 3, c);
}
static void rail() {
  static const uint8_t ic[] = {IC_gauge, IC_list, IC_trophy, IC_power, IC_gear};
  gRect(0, 0, 44, SH, RAIL);
  for (int i = 0; i < 5; i++) {
    bool on = page == i; if (on) { gRect(0, i * 48, 44, 48, PANEL); gRect(0, i * 48, 3, 48, LCYAN); }
    if (pressed(A_PAGE, i)) gRect(0, i * 48, 44, 48, 0xFFFFFF, 30);
    gIcon(23, i * 48 + 24, ic[i], I18, i == P_BLOCK && S.left ? LRED : on ? TXT : DIM); hit(0, i * 48, 44, 48, A_PAGE, i);
  }
}
static void tile(int x, int y, uint32_t c, const char* label, const std::string& v, int ic, int act, int arg) {
  gRound(x, y, 129, 56, 4, c); gIcon(x + 103, y + 31, ic, I40, 0, 55);
  gText(x + 9, y + 13, label, F12, 0xFFFFFF); gText(x + 9, y + 37, v.c_str(), F26B, 0xFFFFFF);
  if (pressed(act, arg)) gRound(x, y, 129, 56, 4, 0xFFFFFF, 40);
  hit(x, y, 129, 56, act, arg);
}
static void dash() {
  header("Dashboard"); char t[48]; uint32_t pc = S.t.total ? (uint64_t)S.t.blocked * 1000 / S.t.total : 0; sprintf(t, "%u.%u%%", (unsigned)pc / 10, (unsigned)pc % 10);
  tile(50, 34, CYAN, "Total queries", commas(S.t.total), IC_globe, A_PAGE, P_LOG);
  tile(185, 34, RED, "Queries blocked", commas(S.t.blocked), IC_hand, A_PAGE, 100 + P_LOG);
  tile(50, 96, AMBER, "Percentage blocked", t, IC_pie, A_PAGE, P_TOP);
  tile(185, 96, GREEN, "Domains on list", commas(blCount()), IC_book, A_PAGE, P_SET);
  gRound(50, 158, 264, 77, 4, PANEL);
  if (S.wifi != WS_OK) { gText(182, 185, "Wi-Fi not connected", F14B, LRED, AC); gText(182, 206, "Retrying. Check Settings if this stays.", F12, DIM, AC); return; }
  if (!S.t.total) {
    gText(182, 176, "Ready. On your phone or PC, set DNS to", F12, DIM, AC); gText(182, 199, ipStr(platIp()).c_str(), F18B, TXT, AC);
    gText(182, 221, "Queries will show up here.", F12, DIM, AC); return;
  }
  gText(58, 168, "Last 24 hours", F12, TXT);
  gRect(176, 165, 7, 7, LGREEN); gText(187, 168, "Allowed", F12, DIM); gRect(240, 165, 7, 7, LRED); gText(251, 168, "Blocked", F12, DIM);
  uint32_t mx = 1; Buck g[48] = {}; for (int i = 0; i < NBUCK; i++) { g[i / 3].total += S.b[i].total; g[i / 3].blocked += S.b[i].blocked; }
  for (auto& b : g) mx = std::max(mx, b.total);
  const int y1 = 230, H = 50; gRect(66, y1 - H, 241, 1, LINE); gRect(66, y1, 241, 1, LINE);
  std::string m = mx < 10000 ? std::to_string(mx) : std::to_string(mx / 1000) + "k"; gText(63, y1 - H + 4, m.c_str(), F12, DIM, AL, 40);
  for (int i = 0; i < 48; i++) {
    int h = ((uint64_t)g[i].total * (H - 8) + mx - 1) / mx, b = g[i].total ? (uint64_t)h * g[i].blocked / g[i].total : 0;
    if (g[i].blocked && !b) b = 1;
    gRect(67 + i * 5, y1 - h, 4, h - b, LGREEN); gRect(67 + i * 5, y1 - b, 4, b, LRED);
  }
}
static void chips(const char* const* n, int cnt, int sel, int act) {
  int w = (264 - (cnt - 1) * 5) / cnt;
  for (int i = 0; i < cnt; i++) button(50 + i * (w + 5), 33, w, 26, n[i], i == sel ? CYAN : PANEL2, act, i, F12);
}
static void beginList(int y0, int contentH) { view0 = y0; view1 = SH; maxScroll = std::max(0, contentH - (SH - y0)); scroll_ = std::min(std::max(scroll_, 0), maxScroll); gClip(y0, SH); }
static void endList() {
  gClip(0, SH); if (maxScroll) { int v = view1 - view0, h = std::max(16, v * v / (v + maxScroll)); gRound(316, view0 + (v - h) * scroll_ / maxScroll, 3, h, 1, DIM, 140); }
}
static uint32_t stCol(int s) { return stBlocked(s) ? LRED : s == ST_FWD ? LGREEN : s == ST_CACHE ? LCYAN : DIM; }
static void logPage() {
  header("Query log"); static const char* const n[] = {"All queries", "Blocked only"}; chips(n, 2, logBlocked, A_LOGF);
  if (S.log.empty()) { gText(182, 140, logBlocked ? "Nothing blocked yet" : "No queries yet", F14, DIM, AC); return; }
  beginList(64, S.log.size() * 34);
  for (size_t i = 0; i < S.log.size(); i++) {
    int y = 64 + i * 34 - scroll_; if (y > SH || y < 30) continue;
    auto& e = S.log[i]; char t[12]; gRect(50, y, 262, 32, pressed(A_LOGROW, i) ? PANEL2 : PANEL); gRect(50, y, 3, 32, stCol(e.st));
    gText(60, y + 10, e.dom, F14, stBlocked(e.st) ? LRED : TXT, AL, 246);
    gText(60, y + 24, (clockStr(e.sec, false) + " \xC2\xB7 " + typeName(e.type, t) + " \xC2\xB7 " + ipStr(e.client)).c_str(), F12, DIM, AL, 176);
    gText(306, y + 24, stBlocked(e.st) ? "Blocked" : stName(e.st), F12, stCol(e.st), AR); hit(50, y, 262, 32, A_LOGROW, i);
  }
  endList();
}
static void topPage() {
  header("Top lists"); static const char* const n[] = {"Blocked", "Allowed", "Clients"}; chips(n, 3, topTab, A_TOPTAB);
  size_t c = topTab < 2 ? S.top.size() : S.cli.size(); if (!c) { gText(182, 140, "Nothing here yet", F14, DIM, AC); return; }
  uint32_t mx = std::max<uint32_t>(1, topTab < 2 ? S.top[0].count : S.cli[0].count); beginList(64, c * 30);
  for (size_t i = 0; i < c; i++) {
    int y = 64 + i * 30 - scroll_; uint32_t v = topTab < 2 ? S.top[i].count : S.cli[i].count; std::string cnt = commas(v), nm = topTab < 2 ? S.top[i].dom : ipStr(S.cli[i].ip);
    if (topTab == 2) nm += " \xC2\xB7 " + std::to_string((uint64_t)S.cli[i].blocked * 100 / v) + "% blocked";
    gRect(50, y, 262, 28, pressed(A_TOPROW, i) ? PANEL2 : PANEL); int w = gWidth(F14B, cnt.c_str());
    gText(58, y + 11, nm.c_str(), F14, TXT, AL, 240 - w); gText(306, y + 11, cnt.c_str(), F14B, TXT, AR);
    gRect(58, y + 22, 248, 3, LINE); gRect(58, y + 22, std::max<int>(2, (uint64_t)v * 248 / mx), 3, topTab == 0 ? LRED : topTab == 1 ? LGREEN : LCYAN);
    if (topTab < 2) hit(50, y, 262, 28, A_TOPROW, i);
  }
  endList();
}
static void blockPage() {
  header("Blocking"); bool on = !S.left; gRound(50, 34, 264, 84, 4, PANEL); gIcon(88, 76, IC_shield, I40, on ? LGREEN : LRED);
  gText(122, 62, on ? "Blocking is on" : "Blocking is off", F18B, TXT); char t[48];
  if (on) strcpy(t, "Filtering ads and trackers"); else if (S.left < 0) strcpy(t, "Until you turn it back on"); else sprintf(t, "Back on in %d:%02d", S.left / 60, S.left % 60);
  gText(122, 88, t, F14, DIM);
  if (on) {
    gText(52, 132, "Turn off for", F12, DIM);
    button(50, 144, 84, 40, "30 sec", PANEL2, A_OFF, 30, F14); button(140, 144, 84, 40, "5 min", PANEL2, A_OFF, 300, F14); button(230, 144, 84, 40, "30 min", PANEL2, A_OFF, 1800, F14);
    button(50, 192, 264, 40, "Turn off until I turn it on", RED, A_OFF, 0);
  } else button(50, 144, 264, 88, "Turn blocking on", GREEN, A_ON, 0, F18B);
}
static void row(int i, const char* k, const std::string& v, int act, uint32_t vc = LCYAN) {
  int y = 34 + i * 36 - scroll_; gRect(50, y, 262, 34, act && pressed(act, 0) ? PANEL2 : PANEL); gText(60, y + 17, k, F14, TXT);
  gText(304, y + 17, v.c_str(), act ? F14B : F14, act ? vc : DIM, AR, 236 - gWidth(F14, k)); if (act) hit(50, y, 262, 34, act);
}
static void setPage() {
  header("Settings"); beginList(30, 4 + 18 * 36); int i = 0; char t[40];
  row(i++, "DNS address", platIp() ? ipStr(platIp()) : "offline", 0);
  row(i++, "Web admin", platIp() ? "http://" + ipStr(platIp()) : "offline", 0); row(i++, "Web login", "admin / " + cfg.webpw, 0);
  row(i++, "Wi-Fi", cfg.ssid.empty() ? "Set up" : cfg.ssid, A_WIFI);
  row(i++, "Keep this IP address", cfg.keepIp ? "On" : "Off", A_KEEP);
  row(i++, "Upstream DNS", cfg.upstream == UP_CUSTOM ? ipStr(cfg.custom) : UPSTREAMS[cfg.upstream].name, A_UP);
  std::string u; { Lock l(G); u = upd.msg; }
  if (upd.busy) { u = upd.count ? commas(upd.count) + " domains" : "Connecting\xE2\x80\xA6"; }
  else if (u.empty() && blBuilt()) { time_t b = blBuilt(); struct tm m; gmtime_r(&b, &m); strftime(t, sizeof t, "%d %b %Y", &m); u = t; }
  row(i++, upd.busy ? "Updating list" : "Update blocklist", u, A_UPD);
  sprintf(t, "%d%%", (cfg.bright * 100 + 127) / 255); row(i++, "Brightness", t, A_BRI);
  sprintf(t, "%d min", cfg.sleepMin); row(i++, "Screen off after", cfg.sleepMin ? t : "Never", A_SLEEP);
  { int y = 34 + i * 36 - scroll_; row(i++, "Time zone", "", 0); int a = abs(cfg.tzMin); sprintf(t, "UTC%c%d:%02d", cfg.tzMin < 0 ? '-' : '+', a / 60, a % 60);
    if (y > 0) { button(156, y + 3, 40, 28, "-", PANEL2, A_TZM); button(268, y + 3, 40, 28, "+", PANEL2, A_TZP); } gText(232, y + 17, t, F14B, LCYAN, AC); }
  row(i++, "Rotate screen", cfg.flip ? "Turned" : "Normal", A_FLIP); row(i++, "Display type", platPanelName(), A_PANEL); row(i++, "Colours look wrong", cfg.colour ? "Variant " + std::to_string(cfg.colour) : "Normal", A_INV);
  row(i++, "Calibrate touch", "Start", A_CAL); row(i++, "Calibrate at every start", cfg.calBoot ? "On" : "Off", A_CALB); row(i++, "Restart", armBoot > nowMs() ? "Tap again" : "Restart", A_BOOT, LRED);
  { std::string m; { Lock l(G); m = fw.st == FW_CHECKING ? "Checking\xE2\x80\xA6" : fw.msg.empty() ? "Check now" : fw.msg; } row(i++, "Software " FW_VERSION, m, A_FWCHK); }
  sprintf(t, "%u KB", (unsigned)platHeap() / 1024); row(i++, "Free memory", t, 0);
  endList();
}
static void bar(const char* t, bool back) {
  gRect(0, 0, SW, 30, HEAD); if (back) { gIcon(18, 15, IC_back, I18, TXT); hit(0, 0, 50, 32, A_BACK); }
  gText(back ? 40 : 12, 15, t, F14B, TXT, AL, 210);
}
static void wifiPage() {
  bar("Choose your Wi-Fi", !cfg.ssid.empty()); button(240, 2, 76, 26, scanning ? "Scanning\xE2\x80\xA6" : "Rescan", PANEL2, A_SCAN, 0, F12);
  if (nets.empty()) { gText(160, 125, scanning ? "Looking for networks\xE2\x80\xA6" : "No networks found", F14, DIM, AC); if (!scanning) gText(160, 146, "This board only supports 2.4 GHz Wi-Fi", F12, DIM, AC); return; }
  beginList(34, nets.size() * 38);
  for (size_t i = 0; i < nets.size(); i++) {
    int y = 34 + i * 38 - scroll_; gRect(6, y, 306, 36, pressed(A_NET, i) ? PANEL2 : PANEL); int q = nets[i].rssi;
    gIcon(26, y + 18, IC_wifi, I18, q > -60 ? LGREEN : q > -75 ? 0xE0A030 : LRED); gText(48, y + 18, nets[i].ssid.c_str(), F14, TXT, AL, 220);
    if (nets[i].lock) gIcon(296, y + 18, IC_lock, I12, DIM);
    hit(6, y, 306, 36, A_NET, i);
  }
  endList();
}
static const char* keyRow(int r) {
  static const char* k[3][4] = {{"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"}, {"1234567890", "!@#$%^&*()", "-_=+[]{}\\|", ";:'\"<>/"}, {"1234567890", "!@#$%^&*()", "-_=+[]{}\\|", "`~?,. "}};
  return k[sym][r];
}
static void keyPage() {
  bar(keyNet.c_str(), true); button(250, 2, 66, 26, "Join", keyBuf.size() >= 8 ? GREEN : PANEL2, A_JOIN);
  gRound(6, 34, 308, 30, 4, PANEL); std::string s = showPw ? keyBuf : std::string(keyBuf.size(), '*');
  while (gWidth(F14, s.c_str()) > 254) s.erase(0, 1);
  if (keyBuf.empty()) gText(14, 49, "Wi-Fi password", F14, DIM); else { gText(14, 49, s.c_str(), F14, TXT); gRect(15 + gWidth(F14, s.c_str()), 41, 2, 16, LCYAN); }
  gIcon(296, 49, showPw ? IC_eyeno : IC_eye, I18, DIM); hit(270, 32, 50, 34, A_SHOW);
  for (int r = 0; r < 4; r++) {
    const char* k = keyRow(r); int n = strlen(k), x0 = (320 - n * 32) / 2;
    for (int i = 0; i < n; i++) {
      char c = k[i]; if (c == ' ') continue;
      if (shift_ && !sym && c >= 'a' && c <= 'z') c -= 32;
      char t[2] = {c, 0}; button(x0 + i * 32 + 1, 69 + r * 34, 30, 31, t, PANEL2, A_KEY, c);
    }
  }
  if (!sym) { gRound(1, 171, 44, 31, 4, shift_ ? CYAN : PANEL); gIcon(23, 186, IC_shift, I12, TXT); hit(1, 171, 44, 33, A_SHIFT); }
  else button(1, 171, 44, 31, sym == 1 ? "1/2" : "2/2", PANEL, A_SHIFT, 0, F12);
  gRound(275, 171, 44, 31, 4, pressed(A_BK, 0) ? RED : PANEL); gIcon(297, 186, IC_bksp, I18, TXT); hit(275, 171, 44, 33, A_BK);
  button(1, 205, 60, 33, sym ? "abc" : "#+=", PANEL, A_SYM); button(65, 205, 160, 33, "space", PANEL2, A_KEY, ' ', F12);
  button(229, 205, 43, 33, ".", PANEL2, A_KEY, '.'); button(276, 205, 43, 33, ",", PANEL2, A_KEY, ',');
}
static void connPage() {
  bool bad = S.wifi == WS_BADPASS || S.wifi == WS_NOTFOUND; gIcon(160, 74, IC_wifi, I40, bad ? LRED : LCYAN);
  gText(160, 122, bad ? "Couldn't connect" : "Connecting\xE2\x80\xA6", F18B, TXT, AC); gText(160, 146, cfg.ssid.c_str(), F14, DIM, AC, 290);
  if (bad) gText(160, 168, S.wifi == WS_BADPASS ? "Check the password and try again" : "Network not found or out of range", F12, LRED, AC);
  button(100, 190, 120, 38, bad ? "Try again" : "Cancel", PANEL2, A_CONNX);
}
static void dialog() {
  gRect(0, 0, SW, SH, 0, 150); hits.clear(); hit(0, 0, SW, SH, A_DLGX); gRound(16, 28, 288, 184, 6, PANEL); hit(16, 28, 288, 184, A_SWALLOW);
  int y = 48; std::string d = dlg.dom, r; if (gWidth(F14B, d.c_str()) > 264) { size_t c = d.size(); while (gWidth(F14B, d.substr(0, c).c_str()) > 264) c--; r = d.substr(c); d.resize(c); }
  gText(28, y, d.c_str(), F14B, TXT); if (!r.empty()) gText(28, y + 18, r.c_str(), F14B, TXT, AL, 264);
  y = 92; char t[12];
  if (dlg.st >= 0) {
    gText(28, y, "Result", F12, DIM); gText(100, y, stName(dlg.st), F14, stCol(dlg.st)); gText(28, y + 19, "Client", F12, DIM); gText(100, y + 19, ipStr(dlg.client).c_str(), F14, TXT);
    gText(28, y + 38, "Type", F12, DIM); gText(100, y + 38, (typeName(dlg.type, t) + std::string("  \xC2\xB7  ") + clockStr(dlg.sec, true)).c_str(), F14, TXT);
  }
  bool al, de; { Lock l(G); al = std::count(cfg.allow.begin(), cfg.allow.end(), dlg.dom); de = std::count(cfg.deny.begin(), cfg.deny.end(), dlg.dom); }
  if (al || de) gText(28, 151, al ? "On your allow list" : "On your block list", F12, al ? LGREEN : LRED);
  if (dlg.dom.size() < (size_t)DOMSZ - 1 && dlg.dom.find('?') == dlg.dom.npos && !dlg.dom.empty()) {
    if (al || de) button(26, 164, 174, 38, "Remove from list", PANEL2, A_DLGCLEAR);
    else { button(26, 164, 84, 38, "Allow", GREEN, A_DLGALLOW); button(116, 164, 84, 38, "Block", RED, A_DLGDENY); }
  }
  button(210, 164, 84, 38, "Close", PANEL2, A_DLGX);
}
static void fwDialog() {
  hits.clear(); char t[64]; std::string v, notes; int st; { Lock l(G); v = fw.ver; notes = fw.notes; st = fw.st; }
  gRect(0, 0, SW, SH, 0, 150); hit(0, 0, SW, SH, A_SWALLOW); gRound(16, 28, 288, 184, 6, PANEL);
  if (st == FW_OFFER) {
    gText(28, 50, "Update available", F18B, TXT); sprintf(t, "Version %s  \xC2\xB7  you have " FW_VERSION, v.c_str()); gText(28, 74, t, F14, LCYAN);
    size_t c = notes.size(); if (gWidth(F12, notes.c_str()) > 264) { while (c && (gWidth(F12, notes.substr(0, c).c_str()) > 264 || notes[c] != ' ')) c--; if (!c) c = 30; }
    gText(28, 97, notes.substr(0, c).c_str(), F12, TXT); if (c < notes.size()) gText(28, 113, notes.c_str() + c + 1, F12, TXT, AL, 264);
    int s = fw.deadline > nowMs() ? (fw.deadline - nowMs() + 999) / 1000 : 0; sprintf(t, "Installs by itself in %d s", s); gText(28, 138, t, F12, DIM);
    gRect(28, 149, 264, 3, LINE); gRect(28, 149, 264 * s / FW_WAIT, 3, LCYAN);
    button(28, 162, 128, 40, "Update now", GREEN, A_FWGO); button(164, 162, 128, 40, "Not now", PANEL2, A_FWNO);
  } else {
    gText(160, 76, st == FW_REBOOT ? "Restarting\xE2\x80\xA6" : ("Installing " + v).c_str(), F18B, TXT, AC); sprintf(t, "%d%%", fw.pct); gText(160, 112, t, F26B, LCYAN, AC);
    gRound(40, 142, 240, 8, 4, LINE); if (fw.pct > 3) gRound(40, 142, 240 * fw.pct / 100, 8, 4, LCYAN); gText(160, 176, "Keep it plugged in. Blocking still works.", F12, DIM, AC);
  }
}
void uiDraw() {
  gClip(0, SH); gRect(0, 0, SW, SH, BG); maxScroll = 0; view0 = view1 = 0;
  switch (page) {
    case P_WIFI: wifiPage(); break; case P_KEY: keyPage(); break; case P_CONN: connPage(); break; case P_CAL: calPage(); break;
    case P_DASH: dash(); break; case P_LOG: logPage(); break; case P_TOP: topPage(); break; case P_BLOCK: blockPage(); break; case P_SET: setPage(); break;
  }
  if (page <= P_SET) rail();
  if (dlg.on) dialog();
  if (page != P_CAL && fw.st >= FW_OFFER) fwDialog();
}
static void join() { prevSsid = cfg.ssid; prevPass = cfg.pass; { Lock l(G); cfg.ssid = keyNet; cfg.pass = keyBuf; } go(P_CONN); platConnect(); }
static void act(int a, int v) {
  switch (a) {
    case A_PAGE: if (v >= 100) { logBlocked = true; v -= 100; } else if (v == P_LOG && page == P_DASH) logBlocked = false; go((Page)v); break;
    case A_LOGF: logBlocked = v; scroll_ = 0; break; case A_TOPTAB: topTab = v; scroll_ = 0; break;
    case A_LOGROW: if (v < (int)S.log.size()) { auto& e = S.log[v]; dlg = {true, e.dom, e.client, e.sec, e.type, e.st}; } break;
    case A_TOPROW: if (v < (int)S.top.size()) dlg = {true, S.top[v].dom, 0, 0, 0, -1}; break;
    case A_DLGX: dlg.on = false; break;
    case A_DLGALLOW: { Lock l(G); listAdd(cfg.allow, dlg.dom); } platSave(); dnsFlushCache(); dlg.on = false; break;
    case A_DLGDENY: { Lock l(G); listAdd(cfg.deny, dlg.dom); } platSave(); dnsFlushCache(); dlg.on = false; break;
    case A_DLGCLEAR: { Lock l(G); listDel(cfg.allow, dlg.dom); listDel(cfg.deny, dlg.dom); } platSave(); dnsFlushCache(); dlg.on = false; break;
    case A_OFF: blockingDisable(v); break; case A_ON: blockingEnable(); dnsFlushCache(); break;
    case A_WIFI: case A_SCAN: if (page != P_WIFI) { go(P_WIFI); nets.clear(); } if (!scanning) { platScan(); scanning = true; } break;
    case A_UP: { Lock l(G); cfg.upstream = (cfg.upstream + 1) % UP_N; if (cfg.upstream == UP_CUSTOM && !cfg.custom) cfg.upstream = 0; } platSave(); dnsFlushCache(); break;
    case A_UPD: if (!upd.busy) platUpdateLists(); break;
    case A_BRI: cfg.bright = cfg.bright > 230 ? 26 : cfg.bright > 170 ? 255 : cfg.bright > 100 ? 191 : cfg.bright > 40 ? 128 : 64; platDisplay(); platSave(); break;
    case A_SLEEP: cfg.sleepMin = cfg.sleepMin == 0 ? 1 : cfg.sleepMin == 1 ? 5 : cfg.sleepMin == 5 ? 15 : 0; platSave(); break;
    case A_TZM: if (cfg.tzMin > -720) cfg.tzMin -= 30; platSave(); break; case A_TZP: if (cfg.tzMin < 840) cfg.tzMin += 30; platSave(); break;
    case A_FLIP: cfg.flip = !cfg.flip; platDisplay(); platSave(); break; case A_INV: cfg.colour = (cfg.colour + 1) & 3; platDisplay(); platSave(); break;
    case A_PANEL: platNextPanel(); break; case A_CAL: uiCalibrate(); break; case A_CALB: cfg.calBoot = !cfg.calBoot; platSave(); break; case A_KEEP: platKeepIp(!cfg.keepIp); break;
    case A_FWCHK: if (fw.st == FW_IDLE) platFwCheck(true); break; case A_FWGO: if (fw.st == FW_OFFER) platFwInstall(); break;
    case A_FWNO: { Lock l(G); if (fw.st == FW_OFFER) { fw.st = FW_IDLE; fw.snooze = nowMs() + 86400000ull; } } break; case A_BOOT: if (armBoot > nowMs()) platRestart(); armBoot = nowMs() + 3000; break;
    case A_NET: if (v < (int)nets.size()) { keyNet = nets[v].ssid; keyLock = nets[v].lock; keyBuf.clear(); shift_ = false; sym = 0; if (keyLock) go(P_KEY); else join(); } break;
    case A_KEY: if (keyBuf.size() < 63) keyBuf += (char)v; shift_ = false; break;
    case A_SHIFT: if (sym) sym = 3 - sym; else shift_ = !shift_; break; case A_SYM: sym = sym ? 0 : 1; break;
    case A_BK: if (!keyBuf.empty()) keyBuf.pop_back(); break; case A_SHOW: showPw = !showPw; break;
    case A_JOIN: if (keyBuf.size() >= 8) join(); break;
    case A_BACK: if (page == P_KEY) go(P_WIFI); else go(P_SET); break;
    case A_CONNX: { bool bad = S.wifi == WS_BADPASS || S.wifi == WS_NOTFOUND; { Lock l(G); cfg.ssid = prevSsid; cfg.pass = prevPass; } platConnect(); go(bad && keyLock ? P_KEY : P_WIFI); } break;
  }
}
void uiTouch(bool d, int x, int y) {
  if (d && !down_) {
    down_ = true; moved = false; tx = lx = x; ty = ly = y; scroll0 = scroll_; pAct = 0;
    for (int i = (int)hits.size() - 1; i >= 0; i--) { auto& h = hits[i]; if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) { pAct = h.act; pArg = h.arg; break; } }
  } else if (d) {
    lx = x; ly = y; if (abs(y - ty) > 10 || abs(x - tx) > 16) moved = true;
    if (moved && !dlg.on && maxScroll && ty >= view0) scroll_ = std::min(std::max(scroll0 - (ly - ty), 0), maxScroll);
  } else if (down_) { down_ = false; if (!moved && pAct) act(pAct, pArg); }
}
