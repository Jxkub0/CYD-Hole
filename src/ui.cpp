// Pi-hole style touch UI. uiFrame() snapshots data, uiDraw() records the picture once per frame, taps are
// resolved against the hit boxes recorded while drawing.
#include "app.h"
#include "gfx.h"
#include <algorithm>
#include <stdio.h>
#include <math.h>
#include <time.h>
enum Page { P_DASH, P_LOG, P_TOP, P_BLOCK, P_SET, P_WIFI, P_KEY, P_CONN, P_CAL, P_LOOK };
enum Act { A_NONE, A_PAGE, A_LOGF, A_LOGROW, A_TOPTAB, A_TOPROW, A_DLGX, A_DLGALLOW, A_DLGDENY, A_DLGCLEAR, A_OFF, A_ON, A_WIFI, A_UP, A_UPD, A_BRI, A_SLEEP, A_TZM, A_TZP,
  A_ROT, A_INV, A_CAL, A_BOOT, A_SCAN, A_NET, A_KEY, A_SHIFT, A_SYM, A_BK, A_SHOW, A_JOIN, A_BACK, A_CONNX, A_SWALLOW, A_CALB, A_KEEP, A_FWCHK, A_FWGO, A_FWNO, A_PANEL, A_FAST, A_FASTOK, A_FASTNO, A_LOOK, A_THEME, A_FONT, A_CLEAR };
uint8_t fontIx = 0;
// Colours are picked to survive the panel's 16-bit colour: neutral greys turn green/brown there, so every theme tints them.
static uint32_t BG, PANEL, PANEL2, RAIL, HEAD, TXT, DIM, LINE, CYAN, RED, AMBER, GREEN, LRED, LGREEN, LCYAN;   // theme in use
static uint32_t* const SLOT[] = {&BG, &PANEL, &PANEL2, &RAIL, &HEAD, &TXT, &DIM, &LINE, &CYAN, &RED, &AMBER, &GREEN, &LRED, &LGREEN, &LCYAN};
static const uint32_t WHITE = 0xFFFFFF;   // on coloured buttons and tiles
static const struct Theme { const char* name; uint32_t c[15]; } THEMES[] = {
  {"Midnight", {0x081018, 0x182439, 0x31456B, 0x000408, 0x101829, 0xFFFFFF, 0xADC2DE, 0x31415A, 0x0875B5, 0xC6303A, 0xAD6508, 0x088A52, 0xFF7D7B, 0x42DB8C, 0x5AC7FF}},
  {"Black",    {0x000000, 0x081018, 0x213452, 0x000000, 0x000000, 0xFFFFFF, 0xA5BAD6, 0x213452, 0x0869A5, 0xB5283A, 0xA56108, 0x087D4A, 0xFF7D7B, 0x42DB8C, 0x5AC7FF}},
  {"Light",    {0xDEE7F7, 0xFFFFFF, 0xC6D3EF, 0xCED7EF, 0xFFFFFF, 0x101829, 0x425173, 0xC6D3EF, 0x0875B5, 0xC6303A, 0xAD6508, 0x088249, 0xB51C31, 0x006D39, 0x005D9C}},
  {"Sand",     {0xF7E7CE, 0xFFF7E7, 0xE7CFA5, 0xEFD7B5, 0xFFF7E7, 0x391C10, 0x6B4931, 0xE7CFA5, 0x29758C, 0xB53D31, 0xA56110, 0x5A7931, 0xAD2821, 0x426110, 0x185D73}},
  {"Purple",   {0x181029, 0x291C42, 0x4A387B, 0x080410, 0x211839, 0xFFFFFF, 0xC6B6E7, 0x4A3468, 0x7349C6, 0xC62D63, 0xAD611F, 0x188263, 0xFF82A5, 0x52DBA5, 0xBD9EFF}},
  {"Forest",   {0x08140C, 0x102818, 0x295139, 0x000800, 0x081C10, 0xFFFFFF, 0xADD3BD, 0x294931, 0x187563, 0xB53831, 0x946508, 0x298239, 0xFF8A73, 0x63DB6B, 0x7BE3BD}},
  {"Ember",    {0x180C08, 0x311810, 0x633829, 0x080400, 0x211008, 0xFFFFFF, 0xE7C3AD, 0x5A3021, 0xB54D18, 0xAD1C31, 0x946108, 0x5A7518, 0xFF8673, 0xB5D752, 0xFFAE42}},
  {"Terminal", {0x000800, 0x001808, 0x00451A, 0x000000, 0x001000, 0x7BFF94, 0x39BE5A, 0x003C14, 0x006129, 0x8C2021, 0x5A5900, 0x00752D, 0xFF7152, 0x42FF6B, 0xADFF42}}};
static const int THEME_N = sizeof THEMES / sizeof *THEMES;
static void look() {
  if (cfg.theme >= THEME_N) cfg.theme = 0;
  if (cfg.font >= FONT_N) cfg.font = 0;
  for (int i = 0; i < 15; i++) *SLOT[i] = THEMES[cfg.theme].c[i];
  fontIx = cfg.font;
}
struct Hit { int16_t x, y, w, h; uint8_t act; int16_t arg; };
static std::vector<Hit> hits; static Page page = P_DASH; static int scroll_ = 0, maxScroll = 0, view0 = 0, view1 = 0;
static bool down_ = false, moved = false; static int tx, ty, scroll0; static int pAct = 0, pArg = 0; static Hit pHit;
static float vel = 0, scrollF = 0; static uint64_t lastMove = 0; static int medY[3], ny = 0;   // momentum, px per ms
// Layout: content spans L..R and ends at VB. Landscape has the menu on the left, portrait at the bottom.
static uint64_t tryEnd = 0;            // while set, the fast display link is on trial
static const int TRY_S = 15;
static bool port; static int X0, CW, L, R, W, VB, oy_;
static void layout() { port = SH > SW; X0 = port ? 0 : 44; CW = SW - X0; L = X0 + 6; R = SW - 6; W = R - L; VB = port ? SH - 48 : SH; oy_ = (SH - 240) / 2; }
static bool logBlocked = false; static int topTab = 0;
static struct { bool on; std::string dom; uint32_t client, sec; uint16_t type; int st; } dlg;
static struct { Totals t; Buck b[NBUCK]; std::vector<LogE> log; std::vector<TopE> top; std::vector<CliE> cli; int left; int wifi; } S;
static std::vector<Net> nets; static bool scanning = false, shift_ = false, showPw = false; static int sym = 0; static std::string keyNet, keyBuf; static bool keyLock;
static std::string prevSsid, prevPass; static uint64_t armBoot = 0, armClear = 0;
static void go(Page p) { page = p; scroll_ = 0; vel = 0; dlg.on = false; }
static void hit(int x, int y, int w, int h, int act, int arg = 0) {
  if (y < gClip0()) { h -= gClip0() - y; y = gClip0(); }
  if (y + h > gClip1()) h = gClip1() - y;
  if (h > 0) hits.push_back({(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint8_t)act, (int16_t)arg});
}
static bool pressed(int act, int arg) { return down_ && !moved && pAct == act && pArg == arg; }
static void button(int x, int y, int w, int h, const char* s, uint32_t c, int act, int arg = 0, const Font& f = F14B) {
  gRound(x, y, w, h, 4, c); uint32_t t = c == PANEL || c == PANEL2 ? TXT : WHITE; if (pressed(act, arg)) gRound(x, y, w, h, 4, t, 50);
  gText(x + w / 2, y + h / 2, s, f, t, AC, w - 6); hit(x, y, w, h, act, arg);
}
static void firstPage() { if (cfg.ssid.empty()) { go(P_WIFI); platScan(); scanning = true; } else go(P_DASH); }
// ---- touch calibration: four targets, least-squares fit, 20 s without a touch keeps the old calibration
static int calX(int i) { return i == 0 || i == 3 ? 24 : SW - 24; }
static int calY(int i) { return i < 2 ? 24 : SH - 24; }
// The calibration is stored for ROT_LAND; the other orientations are turned from there, so rotating needs no new calibration.
static void toBase(int x, int y, int& bx, int& by) { switch (cfg.rot) { case ROT_LAND2: bx = 319 - x; by = 239 - y; break; case ROT_PORT: bx = 319 - y; by = x; break; case ROT_PORT2: bx = y; by = 239 - x; break; default: bx = x; by = y; } }
static void fromBase(int bx, int by, int& x, int& y) { switch (cfg.rot) { case ROT_LAND2: x = 319 - bx; y = 239 - by; break; case ROT_PORT: x = by; y = 319 - bx; break; case ROT_PORT2: x = 239 - by; y = bx; break; default: x = bx; y = by; } }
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
    double v[3] = {C.rx[i] / 4096., C.ry[i] / 4096., 1}, s[2]; int b[2]; toBase(calX(i), calY(i), b[0], b[1]); s[0] = b[0]; s[1] = b[1];
    for (int a = 0; a < 3; a++) { for (int b = 0; b < 3; b++) M[a][b] += v[a] * v[b]; for (int k = 0; k < 2; k++) B[k][a] += v[a] * s[k]; }
  }
  double d = det3(M); if (fabs(d) < 1e-3) return false;
  for (int k = 0; k < 2; k++) for (int c = 0; c < 3; c++) { double T[3][3]; memcpy(T, M, sizeof T); for (int r = 0; r < 3; r++) T[r][c] = B[k][r]; o[k * 3 + c] = det3(T) / d; }
  for (int i = 0; i < 4; i++) for (int k = 0; k < 2; k++) {
    int b[2]; toBase(calX(i), calY(i), b[0], b[1]); double p = o[k * 3] * C.rx[i] / 4096. + o[k * 3 + 1] * C.ry[i] / 4096. + o[k * 3 + 2], s = b[k];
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
  float a = rx / 4096.f, b = ry / 4096.f; const float* c = cfg.cal; int bx = lroundf(c[0] * a + c[1] * b + c[2]), by = lroundf(c[3] * a + c[4] * b + c[5]); fromBase(bx, by, x, y);
  x = std::min(std::max(x, 0), SW - 1); y = std::min(std::max(y, 0), SH - 1); return true;
}
static void calPage() {
  gText(SW / 2, oy_ + 76, "Touch calibration", F18B, TXT, AC); gText(SW / 2, oy_ + 102, C.bad ? "Those taps didn't line up. Try again." : "Tap the centre of each target", F14, C.bad ? LRED : DIM, AC);
  char t[48]; sprintf(t, "%d of 4", C.n + 1); gText(SW / 2, oy_ + 132, t, F14B, LCYAN, AC);
  int left = 20 - (int)((nowMs() - C.t) / 1000); sprintf(t, "Skips in %d s if you don't touch it", std::max(left, 0)); gText(SW / 2, oy_ + 162, cfg.hasCal ? t : "Needed once before touch can work", F12, DIM, AC);
  if (C.boot && S.wifi == WS_OK) gText(SW / 2, oy_ + 180, "Ad blocking is already running", F12, DIM, AC);
  if (C.n < 4) { int x = calX(C.n), y = calY(C.n); uint32_t c = C.wasDown ? LGREEN : LCYAN; gRound(x - 14, y - 14, 29, 29, 14, c); gRound(x - 12, y - 12, 25, 25, 12, BG); gRect(x - 18, y, 37, 1, c); gRect(x, y - 18, 1, 37, c); gRound(x - 3, y - 3, 7, 7, 3, TXT); }
}
// Not every display takes the fast link, and a bad one can't show an error. So it only stays on when someone confirms the picture.
static void tryFast() { tryEnd = nowMs() + TRY_S * 1000; platSpeed(true); }
static void endFast(int keep) { tryEnd = 0; if (keep >= 0) { cfg.fast = keep ? 2 : 1; platSave(); } platSpeed(cfg.fast == 2); }
void uiFrame() {
  S.left = blockingLeft(); S.wifi = platWifiState();
  static bool asked = false; if (!cfg.fast && !asked && !tryEnd && page == P_DASH && S.wifi == WS_OK && fw.st < FW_OFFER) { asked = true; tryFast(); }   // once per start until answered
  if (tryEnd && (nowMs() > tryEnd || fw.st >= FW_OFFER || page == P_CAL)) endFast(-1);
  // Lists hold still under a finger or while coasting, so rows don't jump and taps hit what was shown.
  static int shown = -1; int key = page * 16 + topTab * 2 + logBlocked; bool hold = key == shown && maxScroll && (down_ || vel != 0); shown = key;
  if (scanning && !hold && platScanDone(nets)) scanning = false;
  if (page == P_CONN && S.wifi == WS_OK) { platSave(); go(P_DASH); }
  if (hold) return;
  if (page == P_DASH) { S.t = statTotals(); statBuckets(S.b); }
  if (page == P_LOG) statLog(S.log, logBlocked);
  if (page == P_TOP) { if (topTab < 2) statTop(S.top, topTab == 0, 10); else statClients(S.cli, 10); }
}
static void header(const char* title) {
  gRect(X0, 0, CW, 28, HEAD); gText(X0 + 10, 14, title, F14B, TXT);
  std::string t = epochNow() ? clockStr(epochNow(), false) : ""; gText(SW - 8, 14, t.c_str(), F14, DIM, AR);
  int x = SW - 8 - (t.empty() ? 0 : 44);
  gIcon(x - 8, 14, IC_wifi, I12, S.wifi == WS_OK ? DIM : LRED);
  const char* s = S.left ? "Disabled" : "Active"; uint32_t c = S.left ? LRED : LGREEN; int w = gWidth(F12, s);
  gText(x - 24, 14, s, F12, c, AR); gRound(x - 34 - w, 11, 6, 6, 3, c);
}
static void rail() {
  static const uint8_t ic[] = {IC_gauge, IC_list, IC_trophy, IC_power, IC_gear};
  if (port) gRect(0, VB, SW, 48, RAIL); else gRect(0, 0, 44, SH, RAIL);
  for (int i = 0; i < 5; i++) {
    int x = port ? i * 48 : 0, y = port ? VB : i * 48, w = port ? 48 : 44; bool on = page == i;
    if (on) { gRect(x, y, w, 48, PANEL); if (port) gRect(x, y, w, 3, LCYAN); else gRect(x, y, 3, 48, LCYAN); }
    if (pressed(A_PAGE, i)) gRect(x, y, w, 48, TXT, 30);
    gIcon(x + (port ? 24 : 23), y + (port ? 25 : 24), ic[i], I18, i == P_BLOCK && S.left ? LRED : on ? TXT : DIM); hit(x, y, w, 48, A_PAGE, i);
  }
}
static void tile(int x, int y, uint32_t c, const char* label, const char* brief, const std::string& v, int ic, int act, int arg) {
  int w = (W - 6) / 2; if (gWidth(F12, label) > w - 12) label = brief; int h = port ? 60 : 56; gRound(x, y, w, h, 4, c); gIcon(x + w - 26, y + h / 2 + 3, ic, I40, 0, 55);
  gText(x + 9, y + 13, label, F12, WHITE, AL, w - 12); gText(x + 9, y + h - 19, v.c_str(), gWidth(F26B, v.c_str()) > w - 14 ? F18B : F26B, WHITE);
  if (pressed(act, arg)) gRound(x, y, w, h, 4, WHITE, 40);
  hit(x, y, w, h, act, arg);
}
static void dash() {
  header("Dashboard"); char t[48]; uint32_t pc = S.t.total ? (uint64_t)S.t.blocked * 1000 / S.t.total : 0; sprintf(t, "%u.%u%%", (unsigned)pc / 10, (unsigned)pc % 10);
  int x2 = L + (W + 6) / 2, y2 = port ? 100 : 96;
  tile(L, 34, CYAN, "Total queries", "Queries", commas(S.t.total), IC_globe, A_PAGE, P_LOG);
  tile(x2, 34, RED, "Queries blocked", "Blocked", commas(S.t.blocked), IC_hand, A_PAGE, 100 + P_LOG);
  tile(L, y2, AMBER, "Percentage blocked", "Blocked share", t, IC_pie, A_PAGE, P_TOP);
  tile(x2, y2, GREEN, "Domains on list", "Domains", commas(blCount()), IC_book, A_PAGE, P_SET);
  int y = port ? 166 : 158, h = VB - 5 - y, cx = (L + R) / 2, m = y + h / 2; gRound(L, y, W, h, 4, PANEL);
  if (S.wifi != WS_OK) { gText(cx, m - 11, "Wi-Fi not connected", F14B, LRED, AC); gText(cx, m + 10, "Trying again by itself", F12, DIM, AC); return; }
  if (!S.t.total) {
    gText(cx, m - 21, "Ready. Set your devices' DNS to", F12, DIM, AC); gText(cx, m + 2, ipStr(platIp()).c_str(), F18B, TXT, AC);
    gText(cx, m + 24, "Queries will show up here.", F12, DIM, AC); return;
  }
  gText(L + 8, y + 10, port ? "24 hours" : "Last 24 hours", F12, TXT);
  { int b = R - 12 - gWidth(F12, "Blocked"), a = b - 22 - gWidth(F12, "Allowed"); gRect(a - 11, y + 7, 7, 7, LGREEN); gText(a, y + 10, "Allowed", F12, DIM); gRect(b - 11, y + 7, 7, 7, LRED); gText(b, y + 10, "Blocked", F12, DIM); }
  uint32_t mx = 1; Buck g[48] = {}; for (int i = 0; i < NBUCK; i++) { g[i / 3].total += S.b[i].total; g[i / 3].blocked += S.b[i].blocked; }
  for (auto& b : g) mx = std::max(mx, b.total);
  const int bw = port ? 4 : 5, gx = L + (W - bw * 48) / 2 + (port ? 0 : 4), y1 = y + h - 5, H = h - 27; gRect(gx, y1 - H, bw * 48 + 1, 1, LINE); gRect(gx, y1, bw * 48 + 1, 1, LINE);
  std::string ms = mx < 10000 ? std::to_string(mx) : std::to_string(mx / 1000) + "k"; gText(gx - 3, y1 - H + 4, ms.c_str(), F12, DIM, AL, 40);
  for (int i = 0; i < 48; i++) {
    int h = ((uint64_t)g[i].total * (H - 8) + mx - 1) / mx, b = g[i].total ? (uint64_t)h * g[i].blocked / g[i].total : 0;
    if (g[i].blocked && !b) b = 1;
    gRect(gx + 1 + i * bw, y1 - h, bw - 1, h - b, LGREEN); gRect(gx + 1 + i * bw, y1 - b, bw - 1, b, LRED);
  }
}
static void chips(const char* const* n, int cnt, int sel, int act) {
  int w = (W - (cnt - 1) * 5) / cnt;
  for (int i = 0; i < cnt; i++) button(L + i * (w + 5), 33, w, 26, n[i], i == sel ? CYAN : PANEL2, act, i, F12);
}
static void beginList(int y0, int contentH) { view0 = y0; view1 = page <= P_SET ? VB : SH; maxScroll = std::max(0, contentH - (view1 - y0)); scroll_ = std::min(std::max(scroll_, 0), maxScroll); gClip(y0, view1); }
static void endList() {
  gClip(0, SH); if (maxScroll) { int v = view1 - view0, h = std::max(16, v * v / (v + maxScroll)); gRound(SW - 4, view0 + (v - h) * scroll_ / maxScroll, 3, h, 1, DIM, 140); }
}
static uint32_t stCol(int s) { return stBlocked(s) ? LRED : s == ST_FWD ? LGREEN : s == ST_CACHE ? LCYAN : DIM; }
static void logPage() {
  header("Query log"); static const char* const n[] = {"All queries", "Blocked only"}; chips(n, 2, logBlocked, A_LOGF);
  if (S.log.empty()) { gText((L + R) / 2, 140, logBlocked ? "Nothing blocked yet" : "No queries yet", F14, DIM, AC); return; }
  beginList(64, S.log.size() * 34);
  for (size_t i = 0; i < S.log.size(); i++) {
    int y = 64 + i * 34 - scroll_; if (y > view1 || y < 30) continue;
    auto& e = S.log[i]; char t[12]; gRect(L, y, W - 2, 32, pressed(A_LOGROW, i) ? PANEL2 : PANEL); gRect(L, y, 3, 32, stCol(e.st));
    gText(L + 10, y + 10, e.dom, F14, stBlocked(e.st) ? LRED : TXT, AL, W - 18);
    gText(L + 10, y + 24, (clockStr(e.sec, false) + " \xC2\xB7 " + (port ? "" : typeName(e.type, t) + std::string(" \xC2\xB7 ")) + ipStr(e.client)).c_str(), F12, DIM, AL, W - 88);
    gText(R - 8, y + 24, stBlocked(e.st) ? "Blocked" : stName(e.st), F12, stCol(e.st), AR); hit(L, y, W - 2, 32, A_LOGROW, i);
  }
  endList();
}
static void topPage() {
  header("Top lists"); static const char* const n[] = {"Blocked", "Allowed", "Clients"}; chips(n, 3, topTab, A_TOPTAB);
  size_t c = topTab < 2 ? S.top.size() : S.cli.size(); if (!c) { gText((L + R) / 2, 140, "Nothing here yet", F14, DIM, AC); return; }
  uint32_t mx = std::max<uint32_t>(1, topTab < 2 ? S.top[0].count : S.cli[0].count); beginList(64, c * 30);
  for (size_t i = 0; i < c; i++) {
    int y = 64 + i * 30 - scroll_; if (y > view1 || y < 30) continue; uint32_t v = topTab < 2 ? S.top[i].count : S.cli[i].count; std::string cnt = commas(v), nm = topTab < 2 ? S.top[i].dom : ipStr(S.cli[i].ip);
    if (topTab == 2) nm += " \xC2\xB7 " + std::to_string((uint64_t)S.cli[i].blocked * 100 / v) + (port ? "%" : "% blocked");
    gRect(L, y, W - 2, 28, pressed(A_TOPROW, i) ? PANEL2 : PANEL); int w = gWidth(F14B, cnt.c_str());
    gText(L + 8, y + 11, nm.c_str(), F14, TXT, AL, W - 24 - w); gText(R - 8, y + 11, cnt.c_str(), F14B, TXT, AR);
    gRect(L + 8, y + 22, W - 16, 3, LINE); gRect(L + 8, y + 22, std::max<int>(2, (uint64_t)v * (W - 16) / mx), 3, topTab == 0 ? LRED : topTab == 1 ? LGREEN : LCYAN);
    if (topTab < 2) hit(L, y, W - 2, 28, A_TOPROW, i);
  }
  endList();
}
static void blockPage() {
  header("Blocking"); bool on = !S.left; gRound(L, 34, W, 84, 4, PANEL); int tx = L + (port ? 66 : 72); gIcon(L + (port ? 34 : 38), 76, IC_shield, I40, on ? LGREEN : LRED);
  gText(tx, 62, on ? "Blocking is on" : "Blocking is off", F18B, TXT); char t[48];
  if (on) strcpy(t, port ? "Filtering ads" : "Filtering ads and trackers"); else if (S.left < 0) strcpy(t, "Until you turn it on"); else sprintf(t, "Back on in %d:%02d", S.left / 60, S.left % 60);
  gText(tx, 88, t, F14, DIM);
  if (on) {
    gText(L + 2, 132, "Turn off for", F12, DIM);
    int w = (W - 12) / 3; button(L, 144, w, 40, "30 sec", PANEL2, A_OFF, 30, F14); button(L + w + 6, 144, w, 40, "5 min", PANEL2, A_OFF, 300, F14); button(R - w, 144, w, 40, "30 min", PANEL2, A_OFF, 1800, F14);
    button(L, 192, W, 40, "Turn off until I turn it on", RED, A_OFF, 0);
  } else button(L, 144, W, 88, "Turn blocking on", GREEN, A_ON, 0, F18B);
}
static void row(int i, const char* k, const std::string& v, int act, uint32_t vc = LCYAN) {
  int y = 34 + i * 36 - scroll_; if (y > view1 || y < -6) return; gRect(L, y, W - 2, 34, act && pressed(act, 0) ? PANEL2 : PANEL); gText(L + 10, y + 17, k, F14, TXT);
  int w = W - 28 - gWidth(F14, k); const Font& f = act ? F14B : F14; gText(R - 10, y + 17, v.c_str(), gWidth(f, v.c_str()) > w ? F12 : f, act ? vc : DIM, AR, w); if (act) hit(L, y, W - 2, 34, act);
}
static void setPage() {
  header("Settings"); static const char* const rot[] = {"Landscape", "Landscape, flipped", "Portrait", "Portrait, flipped"}; beginList(30, 4 + 22 * 36); int i = 0; char t[40];
  row(i++, "DNS address", platIp() ? ipStr(platIp()) : "offline", 0);
  row(i++, "Web admin", platIp() ? (port ? "" : "http://") + ipStr(platIp()) : "offline", 0); row(i++, "Web login", "admin / " + cfg.webpw, 0);
  row(i++, "Wi-Fi", cfg.ssid.empty() ? "Set up" : cfg.ssid, A_WIFI);
  row(i++, "Keep this IP address", cfg.keepIp ? "On" : "Off", A_KEEP);
  row(i++, "Upstream DNS", cfg.upstream == UP_CUSTOM ? ipStr(cfg.custom) : UPSTREAMS[cfg.upstream].name, A_UP);
  std::string u; { Lock l(G); u = upd.msg; }
  if (upd.busy) { u = upd.count ? commas(upd.count) + " domains" : "Connecting\xE2\x80\xA6"; }
  else if (u.empty() && blBuilt()) { time_t b = blBuilt(); struct tm m; gmtime_r(&b, &m); strftime(t, sizeof t, "%d %b %Y", &m); u = t; }
  row(i++, upd.busy ? "Updating list" : "Update blocklist", u, A_UPD);
  sprintf(t, "%d%%", (cfg.bright * 100 + 127) / 255); row(i++, "Brightness", t, A_BRI);
  row(i++, "Theme and font", std::string(THEMES[cfg.theme].name) + (port ? "" : std::string(", ") + FONT_NAME[cfg.font]), A_LOOK);
  sprintf(t, "%d min", cfg.sleepMin); row(i++, "Screen off after", cfg.sleepMin ? t : "Never", A_SLEEP);
  { int y = 34 + i * 36 - scroll_; row(i++, "Time zone", "", 0); int a = abs(cfg.tzMin); sprintf(t, "UTC%c%d:%02d", cfg.tzMin < 0 ? '-' : '+', a / 60, a % 60);
    int bw = port ? 32 : 40; if (y > 0 && y < view1) { button(R - 6 - 2 * bw - 72, y + 3, bw, 28, "-", PANEL2, A_TZM); button(R - 6 - bw, y + 3, bw, 28, "+", PANEL2, A_TZP); gText(R - 42 - bw, y + 17, t, gWidth(F14B, t) > 66 ? F12 : F14B, LCYAN, AC); } }
  row(i++, "Rotate screen", rot[cfg.rot], A_ROT); row(i++, "60 fps mode", cfg.fast == 2 ? "On" : "Off", A_FAST); row(i++, "Display type", platPanelName(), A_PANEL); row(i++, "Colours look wrong", cfg.colour ? "Variant " + std::to_string(cfg.colour) : "Normal", A_INV);
  row(i++, "Calibrate touch", "Start", A_CAL); row(i++, "Calibrate at every start", cfg.calBoot ? "On" : "Off", A_CALB); row(i++, "Reset statistics", armClear > nowMs() ? "Tap again" : "Reset", A_CLEAR, LRED); row(i++, "Restart", armBoot > nowMs() ? "Tap again" : "Restart", A_BOOT, LRED);
  { std::string m; { Lock l(G); m = fw.st == FW_CHECKING ? "Checking\xE2\x80\xA6" : fw.msg.empty() ? "Check now" : fw.msg; } row(i++, "Software " FW_VERSION, m, A_FWCHK); }
  sprintf(t, "%u KB", (unsigned)platHeap() / 1024); row(i++, "Free memory", t, 0);
  { int f = platFps(); sprintf(t, "%d fps", f); row(i++, "Last scroll", f ? t : "Not measured yet", 0); }
  endList();
}
static void bar(const char* t, bool back) {
  gRect(0, 0, SW, 30, HEAD); if (back) { gIcon(18, 15, IC_back, I18, TXT); hit(0, 0, 50, 32, A_BACK); }
  gText(back ? 40 : 12, 15, t, F14B, TXT, AL, SW - 110);
}
static void wifiPage() {
  bar("Choose your Wi-Fi", !cfg.ssid.empty()); button(SW - 80, 2, 76, 26, scanning ? "Scanning\xE2\x80\xA6" : "Rescan", PANEL2, A_SCAN, 0, F12);
  if (nets.empty()) { gText(SW / 2, 125, scanning ? "Looking for networks\xE2\x80\xA6" : "No networks found", F14, DIM, AC); if (!scanning) gText(SW / 2, 146, "Only 2.4 GHz Wi-Fi is supported", F12, DIM, AC); return; }
  beginList(34, nets.size() * 38);
  for (size_t i = 0; i < nets.size(); i++) {
    int y = 34 + i * 38 - scroll_; if (y > view1 || y < -10) continue; gRect(6, y, SW - 14, 36, pressed(A_NET, i) ? PANEL2 : PANEL); int q = nets[i].rssi;
    gIcon(26, y + 18, IC_wifi, I18, q > -60 ? LGREEN : q > -75 ? AMBER : LRED); gText(48, y + 18, nets[i].ssid.c_str(), F14, TXT, AL, SW - 84);
    if (nets[i].lock) gIcon(SW - 24, y + 18, IC_lock, I12, DIM);
    hit(6, y, SW - 14, 36, A_NET, i);
  }
  endList();
}
static const char* keyRow(int r) {
  static const char* k[3][4] = {{"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"}, {"1234567890", "!@#$%^&*()", "-_=+[]{}\\|", ";:'\"<>/"}, {"1234567890", "!@#$%^&*()", "-_=+[]{}\\|", "`~?,. "}};
  return k[sym][r];
}
static void keyPage() {
  bar(keyNet.c_str(), true); button(SW - 70, 2, 66, 26, "Join", keyBuf.size() >= 8 ? GREEN : PANEL2, A_JOIN);
  const int kw = SW / 10, kh = port ? 46 : 34, k0 = port ? 82 : 69, fy = port ? 40 : 34;
  gRound(6, fy, SW - 12, 30, 4, PANEL); std::string s = showPw ? keyBuf : std::string(keyBuf.size(), '*');
  while (gWidth(F14, s.c_str()) > SW - 66) s.erase(0, 1);
  if (keyBuf.empty()) gText(14, fy + 15, "Wi-Fi password", F14, DIM); else { gText(14, fy + 15, s.c_str(), F14, TXT); gRect(15 + gWidth(F14, s.c_str()), fy + 7, 2, 16, LCYAN); }
  gIcon(SW - 24, fy + 15, showPw ? IC_eyeno : IC_eye, I18, DIM); hit(SW - 50, fy - 2, 50, 34, A_SHOW);
  for (int r = 0; r < 4; r++) {
    const char* k = keyRow(r); int n = strlen(k), x0 = (SW - n * kw) / 2;
    for (int i = 0; i < n; i++) {
      char c = k[i]; if (c == ' ') continue;
      if (shift_ && !sym && c >= 'a' && c <= 'z') c -= 32;
      char t[2] = {c, 0}; button(x0 + i * kw + 1, k0 + r * kh, kw - 2, kh - 3, t, PANEL2, A_KEY, c);
    }
  }
  int sw = (SW - 7 * kw) / 2 - 4, y = k0 + 3 * kh, h = kh - 3, x = SW - sw - 1;
  if (!sym) { gRound(1, y, sw, h, 4, shift_ ? CYAN : PANEL); gIcon(1 + sw / 2, y + h / 2, IC_shift, I12, shift_ ? WHITE : TXT); hit(1, y, sw, kh, A_SHIFT); }
  else button(1, y, sw, h, sym == 1 ? "1/2" : "2/2", PANEL, A_SHIFT, 0, F12);
  gRound(x, y, sw, h, 4, pressed(A_BK, 0) ? RED : PANEL); gIcon(x + sw / 2, y + h / 2, IC_bksp, I18, pressed(A_BK, 0) ? WHITE : TXT); hit(x, y, sw, kh, A_BK);
  y += kh; h = kh - 1; int a = SW * 3 / 16, b = SW * 43 / 320;
  button(1, y, a, h, sym ? "abc" : "#+=", PANEL, A_SYM); button(a + 5, y, SW - a - 2 * b - 14, h, "space", PANEL2, A_KEY, ' ', F12);
  button(SW - 2 * b - 5, y, b, h, ".", PANEL2, A_KEY, '.'); button(SW - b - 1, y, b, h, ",", PANEL2, A_KEY, ',');
}
static void connPage() {
  bool bad = S.wifi == WS_BADPASS || S.wifi == WS_NOTFOUND; gIcon(SW / 2, oy_ + 74, IC_wifi, I40, bad ? LRED : LCYAN);
  gText(SW / 2, oy_ + 122, bad ? "Couldn't connect" : "Connecting\xE2\x80\xA6", F18B, TXT, AC); gText(SW / 2, oy_ + 146, cfg.ssid.c_str(), F14, DIM, AC, SW - 30);
  if (bad) gText(SW / 2, oy_ + 168, S.wifi == WS_BADPASS ? "Check the password and try again" : "Network not found or out of range", F12, LRED, AC);
  button(SW / 2 - 60, oy_ + 190, 120, 38, bad ? "Try again" : "Cancel", PANEL2, A_CONNX);
}
static size_t fits(const Font& f, const char* s, int w, bool words) {   // how many characters fit on a line
  size_t n = strlen(s); if (gWidth(f, s) <= w) return n;
  std::string t(s); while (n > 1 && gWidth(f, t.c_str()) > w) t.resize(--n);
  if (words) { size_t k = n; while (k && s[k] != ' ') k--; if (k) n = k; }
  return n;
}
static void dialog() {
  int bw = std::min(288, SW - 12), x = (SW - bw) / 2, y = (SH - 184) / 2, w = bw - 24;
  gRect(0, 0, SW, SH, 0, 150); hits.clear(); hit(0, 0, SW, SH, A_DLGX); gRound(x, y, bw, 184, 6, PANEL); hit(x, y, bw, 184, A_SWALLOW);
  size_t c = fits(F14B, dlg.dom.c_str(), w, false); gText(x + 12, y + 20, dlg.dom.substr(0, c).c_str(), F14B, TXT); if (c < dlg.dom.size()) gText(x + 12, y + 38, dlg.dom.c_str() + c, F14B, TXT, AL, w);
  char t[12]; int c2 = x + (port ? 60 : 84);
  if (dlg.st >= 0) {
    gText(x + 12, y + 64, "Result", F12, DIM); gText(c2, y + 64, stName(dlg.st), F14, stCol(dlg.st)); gText(x + 12, y + 83, "Client", F12, DIM); gText(c2, y + 83, ipStr(dlg.client).c_str(), F14, TXT);
    gText(x + 12, y + 102, "Type", F12, DIM); gText(c2, y + 102, (typeName(dlg.type, t) + std::string(" \xC2\xB7 ") + clockStr(dlg.sec, true)).c_str(), F14, TXT);
  }
  bool al, de; { Lock l(G); al = std::count(cfg.allow.begin(), cfg.allow.end(), dlg.dom); de = std::count(cfg.deny.begin(), cfg.deny.end(), dlg.dom); }
  if (al || de) gText(x + 12, y + 123, al ? "On your allow list" : "On your block list", F12, al ? LGREEN : LRED);
  int b = (bw - 32) / 3, by = y + 136;
  if (dlg.dom.size() < (size_t)DOMSZ - 1 && dlg.dom.find('?') == dlg.dom.npos && !dlg.dom.empty()) {
    if (al || de) button(x + 10, by, 2 * b + 6, 38, "Remove from list", PANEL2, A_DLGCLEAR);
    else { button(x + 10, by, b, 38, "Allow", GREEN, A_DLGALLOW); button(x + 16 + b, by, b, 38, "Block", RED, A_DLGDENY); }
  }
  button(x + bw - 10 - b, by, b, 38, "Close", PANEL2, A_DLGX);
}
static void fwDialog() {
  hits.clear(); char t[64]; std::string v, notes; int st; { Lock l(G); v = fw.ver; notes = fw.notes; st = fw.st; }
  int bw = std::min(288, SW - 12), bh = port ? 212 : 184, x = (SW - bw) / 2, y = (SH - bh) / 2, w = bw - 24, m = SW / 2;
  gRect(0, 0, SW, SH, 0, 150); hit(0, 0, SW, SH, A_SWALLOW); gRound(x, y, bw, bh, 6, PANEL);
  if (st == FW_OFFER) {
    gText(x + 12, y + 22, "Update available", F18B, TXT); sprintf(t, "Version %s \xC2\xB7 you have " FW_VERSION, v.c_str()); gText(x + 12, y + 46, t, port ? F12 : F14, LCYAN);
    const char* p = notes.c_str(); for (int i = 0, n = port ? 4 : 2; i < n && *p; i++) { size_t c = i == n - 1 ? strlen(p) : fits(F12, p, w, true); gText(x + 12, y + 69 + i * 16, std::string(p, c).c_str(), F12, TXT, AL, w); p += c; while (*p == ' ') p++; }
    int e = y + bh, s = fw.deadline > nowMs() ? (fw.deadline - nowMs() + 999) / 1000 : 0; sprintf(t, "Installs by itself in %d s", s); gText(x + 12, e - 74, t, F12, DIM);
    gRect(x + 12, e - 63, w, 3, LINE); gRect(x + 12, e - 63, w * s / FW_WAIT, 3, LCYAN);
    int b = (w - 8) / 2; button(x + 12, e - 50, b, 40, "Update now", GREEN, A_FWGO); button(x + bw - 12 - b, e - 50, b, 40, "Not now", PANEL2, A_FWNO);
  } else {
    gText(m, y + 48, st == FW_REBOOT ? "Restarting\xE2\x80\xA6" : ("Installing " + v).c_str(), F18B, TXT, AC); sprintf(t, "%d%%", fw.pct); gText(m, y + 84, t, F26B, LCYAN, AC);
    int b = w - 24; gRound(x + 24, y + 114, b, 8, 4, LINE); if (fw.pct > 3) gRound(x + 24, y + 114, b * fw.pct / 100, 8, 4, LCYAN); gText(m, y + 148, port ? "Keep it plugged in" : "Keep it plugged in. Blocking still works.", F12, DIM, AC);
  }
}
static void fastDialog() {
  hits.clear(); int bw = std::min(288, SW - 12), x = (SW - bw) / 2, y = (SH - 184) / 2, w = bw - 24, b = (w - 8) / 2, e = y + 184; char t[40];
  gRect(0, 0, SW, SH, 0, 150); hit(0, 0, SW, SH, A_SWALLOW); gRound(x, y, bw, 184, 6, PANEL);
  gText(x + 12, y + 22, "Trying 60 fps mode", F18B, TXT); gText(x + 12, y + 50, "Is the picture clean?", F14, TXT); gText(x + 12, y + 72, "If it flickers or has wrong", F12, DIM); gText(x + 12, y + 88, "dots, just wait.", F12, DIM);
  int s = tryEnd > nowMs() ? (tryEnd - nowMs() + 999) / 1000 : 0; sprintf(t, "Switches back in %d s", s); gText(x + 12, e - 74, t, F12, DIM);
  gRect(x + 12, e - 63, w, 3, LINE); gRect(x + 12, e - 63, w * s / TRY_S, 3, LCYAN);
  button(x + 12, e - 50, b, 40, "Keep it", GREEN, A_FASTOK); button(x + bw - 12 - b, e - 50, b, 40, "Switch back", PANEL2, A_FASTNO);
}
static void lookPage() {     // every choice is shown in its own colours or letters
  bar("Theme and font", true); const int g = 6, w = (SW - 14 - g) / 2, h = 40, st = h + g; int tr = (THEME_N + 1) / 2, fr = (FONT_N + 1) / 2;
  beginList(30, 48 + (tr + fr) * st); int y = 30 - scroll_;
  auto cell = [&](int i, int y, bool sel, int act) { int x = 6 + i % 2 * (w + g); y += i / 2 * st; if (sel || pressed(act, i)) gRound(x - 2, y - 2, w + 4, h + 4, 6, sel ? LCYAN : DIM); else gRound(x - 1, y - 1, w + 2, h + 2, 5, PANEL2); hit(x, y, w, h, act, i); return std::make_pair(x, y); };
  gText(8, y + 12, "Theme", F12, DIM); y += 24;
  for (int i = 0; i < THEME_N; i++) {
    auto& c = THEMES[i].c; auto p = cell(i, y, i == cfg.theme, A_THEME); gRound(p.first, p.second, w, h, 4, c[1]); gText(p.first + 10, p.second + 13, THEMES[i].name, F14B, c[5], AL, w - 32);
    if (i == cfg.theme) gIcon(p.first + w - 14, p.second + 13, IC_check, I12, c[14]);
    for (int k = 0, b = (w - 20) / 4; k < 4; k++) gRect(p.first + 10 + k * b, p.second + 27, b - 3, 6, c[8 + k]);
  }
  y += tr * st; gText(8, y + 12, "Font", F12, DIM); y += 24;
  for (int i = 0; i < FONT_N; i++) {
    auto p = cell(i, y, i == cfg.font, A_FONT); gRound(p.first, p.second, w, h, 4, PANEL); gText(p.first + 10, p.second + h / 2, FONT_NAME[i], TEXT[i][3], TXT);
    if (i == cfg.font) gIcon(p.first + w - 14, p.second + h / 2, IC_check, I12, LCYAN);
  }
  endList();
}
void uiDraw() {
  look(); layout(); gBegin(); hits.clear(); gRect(0, 0, SW, SH, BG); maxScroll = 0; view0 = view1 = 0;
  switch (page) {
    case P_WIFI: wifiPage(); break; case P_KEY: keyPage(); break; case P_CONN: connPage(); break; case P_CAL: calPage(); break; case P_LOOK: lookPage(); break;
    case P_DASH: dash(); break; case P_LOG: logPage(); break; case P_TOP: topPage(); break; case P_BLOCK: blockPage(); break; case P_SET: setPage(); break;
  }
  if (page <= P_SET) rail();
  if (dlg.on) dialog();
  if (page != P_CAL && fw.st >= FW_OFFER) fwDialog(); else if (tryEnd) fastDialog();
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
    case A_ROT: { static const uint8_t next[] = {ROT_PORT, ROT_PORT2, ROT_LAND2, ROT_LAND}; cfg.rot = next[cfg.rot]; platDisplay(); platSave(); } break;   // a quarter turn each time
    case A_LOOK: go(P_LOOK); break; case A_THEME: cfg.theme = v; platSave(); break; case A_FONT: cfg.font = v; platSave(); break;
    case A_CLEAR: if (armClear > nowMs()) { armClear = 0; statClear(); S.log.clear(); S.top.clear(); S.cli.clear(); } else armClear = nowMs() + 3000; break;
    case A_INV: cfg.colour = (cfg.colour + 1) & 3; platDisplay(); platSave(); break;
    case A_PANEL: platNextPanel(); break; case A_FAST: if (cfg.fast == 2) endFast(0); else tryFast(); break; case A_FASTOK: endFast(1); break; case A_FASTNO: endFast(0); break; case A_CAL: uiCalibrate(); break; case A_CALB: cfg.calBoot = !cfg.calBoot; platSave(); break; case A_KEEP: platKeepIp(!cfg.keepIp); break;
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
static bool fwShown() { return page != P_CAL && (tryEnd || fw.st >= FW_OFFER); }   // a window covers the page
static void scrollTo(float v) { scrollF = std::min(std::max(v, 0.f), (float)maxScroll); if (scrollF != v) vel = 0; scroll_ = lroundf(scrollF); }
void uiTouch(bool d, int x, int y) {
  uint64_t n = nowMs();
  if (d && !down_) {
    down_ = true; moved = vel != 0; tx = x; ty = y; scroll0 = scroll_; vel = 0; pAct = 0; pHit = {}; lastMove = n; medY[0] = medY[1] = medY[2] = y; ny = 0;   // touching a coasting list only stops it
    for (int i = (int)hits.size() - 1; i >= 0; i--) { auto& h = hits[i]; if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) { pAct = h.act; pArg = h.arg; pHit = h; break; } }
  } else if (d) {
    bool can = maxScroll && !dlg.on && !fwShown() && ty >= view0 && ty < view1;
    if (!can) { moved = x < pHit.x - 12 || x > pHit.x + pHit.w + 12 || y < pHit.y - 12 || y > pHit.y + pHit.h + 12; return; }   // a shaky finger on a button still counts
    int was = std::max(std::min(medY[0], medY[1]), std::min(std::max(medY[0], medY[1]), medY[2])); medY[ny++ % 3] = y;     // middle of three: drops the odd wild reading
    int now = std::max(std::min(medY[0], medY[1]), std::min(std::max(medY[0], medY[1]), medY[2]));
    if (!moved && abs(now - ty) > 8) { moved = true; ty += now > ty ? 8 : -8; }
    if (moved) { float dt = n - lastMove; if (dt >= 1) { vel += (std::min(std::max((was - now) / dt, -3.f), 3.f) - vel) * std::min(1.f, dt / 40); lastMove = n; } float v = vel; scrollTo(scroll0 - (now - ty)); vel = v; }
  } else if (down_) { down_ = false; if (!moved) { vel = 0; if (pAct) act(pAct, pArg); } else if (fabsf(vel) < .08f || !maxScroll) vel = 0; }
}
bool uiTick(float ms) {   // coasting after a flick; true = something is moving
  if (down_ || vel == 0) return false;
  if (!maxScroll || dlg.on || fwShown()) { vel = 0; return false; }
  scrollTo(scrollF + vel * ms); vel *= expf(-ms / 350); if (fabsf(vel) < .02f) vel = 0;
  return true;
}
bool uiScrolling() { return vel != 0 || (down_ && moved && maxScroll); }

#if QEMU_TEST == 5
void uiDebug(char* o) { sprintf(o, "page %d hits %d down %d moved %d act %d vel %.2f try %d scroll %d/%d", page, (int)hits.size(), down_, moved, pAct, vel, tryEnd != 0, scroll_, maxScroll); }
#endif
