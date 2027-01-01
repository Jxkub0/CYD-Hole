// ESP32-2432S028 ("Cheap Yellow Display") platform layer.
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_netif.h>
#include <esp_ota_ops.h>
#include <functional>
#include <mbedtls/sha256.h>
#include <esp_partition.h>
#include <esp_random.h>
#include <time.h>
#include "display.h"
#include "app.h"
#include "gfx.h"
int DNS_PORT = 53, WEB_PORT = 80;
static Preferences nv; static const int BOOT_BTN = 0; static uint16_t *strip, *sendBuf;
static const esp_partition_t* part[2]; static const uint8_t* pmap[2];

uint64_t nowMs() { return esp_timer_get_time() / 1000; }
uint32_t epochNow() { time_t t = time(nullptr); return t > 1700000000 ? t : 0; }
uint32_t rnd() { return esp_random(); }
uint32_t platHeap() { return ESP.getFreeHeap(); }
std::string platMac() { return WiFi.macAddress().c_str(); }
uint32_t platIp() { return WiFi.localIP(); }
uint32_t platGateway() { return WiFi.gatewayIP(); }
int platRssi() { return WiFi.RSSI(); }
void platRestart() { statSave(); delay(200); ESP.restart(); }

// ---- settings
static std::string joinL(const std::vector<std::string>& v) { std::string o; for (auto& s : v) o += s + "\n"; return o; }
static std::vector<std::string> splitL(const String& s) { std::vector<std::string> v; std::string c; for (size_t i = 0; i < s.length(); i++) if (s[i] == '\n') { if (!c.empty()) v.push_back(c); c.clear(); } else c += s[i]; return v; }
static void putS(const char* k, const std::string& v) { if (nv.getString(k, "") != v.c_str()) nv.putString(k, v.c_str()); }   // skip unchanged keys, saves flash
// Fixed size with spare room, so newer and older firmware can read each other's settings. Only use up "spare".
struct Blob { uint32_t cu, ip, gw, mask; float cal[6]; int16_t tz; uint8_t up, br, sl, inv, fl, hc, cb, ki, pn, fa, th, fo; uint8_t spare[66]; };
void platSave() {
  Lock l(G); putS("ssid", cfg.ssid); putS("pass", cfg.pass); putS("webpw", cfg.webpw); putS("allow", joinL(cfg.allow)); putS("deny", joinL(cfg.deny)); putS("lists", joinL(cfg.lists));
  Blob b = {}; b.cu = cfg.custom; b.tz = cfg.tzMin; b.up = cfg.upstream; b.br = cfg.bright; b.sl = cfg.sleepMin; b.inv = cfg.colour; b.fl = cfg.rot; b.hc = cfg.hasCal; b.cb = cfg.calBoot; b.ki = cfg.keepIp; b.pn = cfg.panel; b.fa = cfg.fast; b.th = cfg.theme; b.fo = cfg.font;
  b.ip = cfg.ip; b.gw = cfg.gw; b.mask = cfg.mask; memcpy(b.cal, cfg.cal, sizeof b.cal); nv.putBytes("cfg2", &b, sizeof b); putS("fwtried", cfg.fwTried);
}
static void load() {
  nv.begin("cydhole", false); auto g = [](const char* k) { return std::string(nv.getString(k, "").c_str()); };
  cfg.ssid = g("ssid"); cfg.pass = g("pass"); cfg.webpw = g("webpw"); cfg.allow = splitL(nv.getString("allow", "")); cfg.deny = splitL(nv.getString("deny", "")); cfg.lists = splitL(nv.getString("lists", ""));
  cfg.fwTried = g("fwtried"); Blob b;
  if (nv.getBytes("cfg2", &b, sizeof b) == sizeof b) {
    cfg.custom = b.cu; cfg.tzMin = b.tz; cfg.upstream = b.up < UP_N ? b.up : 0; cfg.bright = b.br < 20 ? 20 : b.br; cfg.sleepMin = b.sl; cfg.colour = b.inv & 3; cfg.rot = b.fl & 3; cfg.hasCal = b.hc; cfg.calBoot = b.cb; cfg.keepIp = b.ki; cfg.fast = b.fa < 3 ? b.fa : 0; cfg.theme = b.th; cfg.font = b.fo; cfg.panel = b.pn < PANEL_N ? b.pn : 0;
    cfg.ip = b.ip; cfg.gw = b.gw; cfg.mask = b.mask; memcpy(cfg.cal, b.cal, sizeof b.cal);
  }
  if (cfg.lists.empty()) cfg.lists = {DEFAULT_LIST};
}

// ---- blocklist flash
const uint8_t* slotPtr(int s) { return pmap[s]; }
bool slotRead(int s, uint32_t o, void* p, uint32_t n) { return esp_partition_read(part[s], o, p, n) == ESP_OK; }
bool slotErase(int s, uint32_t o, uint32_t n) { return esp_partition_erase_range(part[s], o, n) == ESP_OK; }
bool slotWrite(int s, uint32_t o, const void* p, uint32_t n) { return esp_partition_write(part[s], o, p, n) == ESP_OK; }

// ---- Wi-Fi
static volatile int wst = WS_IDLE; static volatile uint64_t downSince = 0; static volatile bool scanReq = false;
static void useUpstreamDns() {   // our own lookups must not loop back through ourselves
  esp_netif_t* n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"); uint32_t ip = upstreamIp(false); if (!n || !ip) return;
  esp_netif_dns_info_t d = {}; d.ip.type = ESP_IPADDR_TYPE_V4; d.ip.u_addr.ip4.addr = ip; esp_netif_set_dns_info(n, ESP_NETIF_DNS_MAIN, &d);
  ip = upstreamIp(true); d.ip.u_addr.ip4.addr = ip; esp_netif_set_dns_info(n, ESP_NETIF_DNS_BACKUP, &d);
}
static void onWifi(arduino_event_id_t e, arduino_event_info_t i) {
  if (e == ARDUINO_EVENT_WIFI_STA_GOT_IP) { wst = WS_OK; useUpstreamDns(); }
  else if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    if (wst == WS_OK) downSince = nowMs();
    int r = i.wifi_sta_disconnected.reason; if (r == WIFI_REASON_ASSOC_LEAVE) return;
    wst = r == WIFI_REASON_NO_AP_FOUND ? WS_NOTFOUND : r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_AUTH_EXPIRE ? WS_BADPASS : WS_CONNECTING;
  }
}
int platWifiState() { return wst; }
void platConnect() {
  WiFi.disconnect(); if (cfg.ssid.empty()) { wst = WS_IDLE; return; }
  if (cfg.keepIp && cfg.ip) WiFi.config(IPAddress(cfg.ip), IPAddress(cfg.gw), IPAddress(cfg.mask), IPAddress(upstreamIp(false) ? upstreamIp(false) : cfg.gw)); else WiFi.config(IPAddress(), IPAddress(), IPAddress());
  wst = WS_CONNECTING; downSince = nowMs(); WiFi.begin(cfg.ssid.c_str(), cfg.pass.empty() ? nullptr : cfg.pass.c_str());
}
void platKeepIp(bool on) {
  if (on && wst != WS_OK) return;
  { Lock l(G); cfg.keepIp = on; if (on) { cfg.ip = WiFi.localIP(); cfg.gw = WiFi.gatewayIP(); cfg.mask = WiFi.subnetMask(); } } platSave(); if (!on) platConnect();
}
void platScan() { WiFi.scanDelete(); if (wst != WS_OK) WiFi.disconnect(); WiFi.scanNetworks(true); scanReq = true; }
bool platScanDone(std::vector<Net>& out) {
  int n = WiFi.scanComplete(); if (n == WIFI_SCAN_RUNNING) return false;
  out.clear(); for (int i = 0; i < n; i++) { std::string s = WiFi.SSID(i).c_str(); bool dup = s.empty(); for (auto& o : out) dup |= o.ssid == s; if (!dup && out.size() < 20) out.push_back({s, (int)WiFi.RSSI(i), WiFi.encryptionType(i) != WIFI_AUTH_OPEN}); }
  WiFi.scanDelete(); scanReq = false; return true;
}

// ---- blocklist download
static uint32_t nextUpd = 0;
static void setMsg(const char* m) { Lock l(G); upd.msg = m; }
typedef std::function<const char*(const char*, int)> Sink;   // returns an error text or null
static const char* fetch(const std::string& url, const Sink& sink) {
  esp_http_client_config_t c = {}; c.url = url.c_str(); c.crt_bundle_attach = esp_crt_bundle_attach; c.timeout_ms = 15000; c.buffer_size = 2048; c.buffer_size_tx = 1024; c.max_redirection_count = 5; c.user_agent = "cyd-hole";
  auto h = esp_http_client_init(&c); if (!h) return "Bad address"; const char* err = nullptr; static char buf[2048];
  for (int hop = 0; ; hop++) {
    if (esp_http_client_open(h, 0) != ESP_OK) { err = "No connection"; break; }
    esp_http_client_fetch_headers(h); int st = esp_http_client_get_status_code(h);
    if (st >= 301 && st <= 308 && hop < 5) { esp_http_client_set_redirection(h); esp_http_client_close(h); continue; }
    if (st != 200) { err = "File not found"; break; }
    for (;;) {
      int n = esp_http_client_read(h, buf, sizeof buf); if (n < 0) { err = "Download failed"; break; }
      if (!n) { if (!esp_http_client_is_complete_data_received(h)) err = "Download cut off"; break; }
      if ((err = sink(buf, n))) break;
      vTaskDelay(1);
    }
    break;
  }
  esp_http_client_cleanup(h); return err;
}
static void updTask(void*) {
  std::vector<std::string> urls; { Lock l(G); urls = cfg.lists; } const char* err = nullptr; useUpstreamDns();
  ListBuilder* b = lbNew(); if (!b) err = "Out of memory";
  for (auto& u : urls) { if (err) break; err = fetch(u, [&](const char* p, int n) -> const char* { if (!lbFeed(b, p, n)) return "List too big"; upd.count = lbCount(b); return nullptr; }); if (!err) lbLineBreak(b); }
  if (!err && !lbCommit(b, epochNow())) err = "Update failed";
  if (b) lbFree(b);
  setMsg(err ? err : ""); dnsFlushCache(); nextUpd = nowMs() / 1000 + (err ? 6 * 3600 : 24 * 3600); upd.busy = false;
  urls = {}; urls.shrink_to_fit(); vTaskDelete(nullptr);
}
// ---- firmware update
extern "C" bool verifyRollbackLater() { return true; }   // a new version must run for a while first, else the bootloader goes back
static std::string fwBase = FW_BASE; static uint32_t nextFw = 5;
static bool fwBusy() { return fw.st == FW_CHECKING || fw.st == FW_LOADING || fw.st == FW_REBOOT; }
static void fwCheckTask(void* man) {
  std::string m; useUpstreamDns(); const char* e = fetch(fwBase + "latest.txt", [&](const char* p, int n) -> const char* { if (m.size() + n > 1024) return "Bad update file"; m.append(p, n); return nullptr; });
  if (e) { Lock l(G); fw.msg = e; fw.st = FW_IDLE; } else fwParse(m, man);
  nextFw = nowMs() / 1000 + 300; m = {}; m.shrink_to_fit(); vTaskDelete(nullptr);
}
void platFwCheck(bool manual) {
  if (fw.st != FW_IDLE || upd.busy) return;
  { Lock l(G); if (wst != WS_OK) { fw.msg = "Not connected"; return; } fw.st = FW_CHECKING; }
  if (xTaskCreatePinnedToCore(fwCheckTask, "fwc", 10240, (void*)(intptr_t)manual, 1, nullptr, 0) != pdPASS) { Lock l(G); fw.st = FW_IDLE; fw.msg = "Out of memory"; nextFw = nowMs() / 1000 + 600; }
}
static const char* fwInstall() {
  std::string url, want; uint32_t size, got = 0; { Lock l(G); url = fwBase + fw.file; want = fw.sha; size = fw.size; cfg.fwTried = fw.ver; platSave(); }
  const esp_partition_t* to = esp_ota_get_next_update_partition(nullptr); esp_ota_handle_t h; if (!to || size > to->size) return "Update too big";
  if (esp_ota_begin(to, OTA_WITH_SEQUENTIAL_WRITES, &h) != ESP_OK) return "Update failed";
  mbedtls_sha256_context c; mbedtls_sha256_init(&c); mbedtls_sha256_starts(&c, 0); useUpstreamDns();
  const char* e = fetch(url, [&](const char* p, int n) -> const char* {
    got += n; if (got > size) return "Wrong file size";
    mbedtls_sha256_update(&c, (const uint8_t*)p, n); fw.pct = (uint64_t)got * 100 / size; return esp_ota_write(h, p, n) == ESP_OK ? nullptr : "Flash error"; });
  uint8_t d[32]; char hex[65]; mbedtls_sha256_finish(&c, d); mbedtls_sha256_free(&c); for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", d[i]);
  if (!e && (got != size || want != hex)) e = "Damaged download";
  if (e) { esp_ota_abort(h); return e; }
  if (esp_ota_end(h) != ESP_OK || esp_ota_set_boot_partition(to) != ESP_OK) return "Bad update file";
  return nullptr;
}
static void fwTask(void*) {
  const char* e = fwInstall();
  if (!e) { fw.st = FW_REBOOT; statSave(); delay(1500); ESP.restart(); }
  { Lock l(G); cfg.fwTried.clear(); platSave(); fw.msg = e; fw.st = FW_IDLE; } nextFw = nowMs() / 1000 + 3600; vTaskDelete(nullptr);   // download problem: offer again later
}
void platFwInstall() {
  { Lock l(G); if (fw.st != FW_OFFER) return; if (upd.busy) { fw.deadline = nowMs() + 15000; return; } fw.pct = 0; fw.st = FW_LOADING; }
  if (xTaskCreatePinnedToCore(fwTask, "fw", 10240, nullptr, 1, nullptr, 0) != pdPASS) { Lock l(G); fw.st = FW_IDLE; fw.msg = "Out of memory"; }
}
void platUpdateLists() {
  if (upd.busy) return; if (fwBusy()) { setMsg("Busy, try again"); return; } if (wst != WS_OK) { setMsg("Not connected"); return; }
  upd.count = 0; upd.busy = true; if (xTaskCreatePinnedToCore(updTask, "upd", 10240, nullptr, 1, nullptr, 0) != pdPASS) { upd.busy = false; setMsg("Out of memory"); }
}

// ---- display
static bool asleep = false;
static bool repaint = true;           // the display no longer shows what we last sent
static int band = 0;                  // part of the screen to resend anyway, see loop()
void platDisplay() { lcdp->waitDMA(); lcdOrient(panelType, cfg.rot, cfg.colour); SW = cfg.rot < ROT_PORT ? 320 : 240; SH = 560 - SW; repaint = true; if (!asleep) lcdp->setBrightness(cfg.bright); }
void platSpeed(bool fast) { lcdp->waitDMA(); lcdp->getPanel()->getBus()->setClock(fast ? 80000000 : 40000000); repaint = true; }
std::string platPanelName() { static const char* n[] = {"Type A", "Type B", "Type C", "Type A, old tone"}; return n[panelType]; }
void platNextPanel() { static const uint8_t next[] = {PANEL_A_OLDTONE, PANEL_ST7789, PANEL_A, PANEL_ILI9341}; cfg.panel = next[panelType]; cfg.colour = 0; lcdType(cfg.panel); platSpeed(cfg.fast == 2); platDisplay(); platSave(); }
static void draw() {
  static const GfxOut out = {[](int x, int y, int w, int h, const uint16_t* p) { lcdp->setAddrWindow(x, y, w, h); lcdp->writePixelsDMA((const lgfx::swap565_t*)p, w * h); }, []() { lcdp->waitDMA(); }};
  uiFrame(); uiDraw(); lcdp->startWrite(); gFlush(out, strip, sendBuf, repaint ? G_ALL : band); lcdp->endWrite(); repaint = false; band = 0;
}
static int lastFps = 0; int platFps() { return lastFps; }
static void countFps(bool moving) {   // frames per second while a list moves, shown in Settings
  static uint32_t t0 = 0, n = 0; uint32_t t = millis(); if (moving) { if (!n++) t0 = t; return; }
  if (n > 20 && t > t0) lastFps = (n * 1000 + (t - t0) / 2) / (t - t0); n = 0;
}
#if QEMU_TEST == 5
static bool fakeOn = false; static int fakeX, fakeY;     // scripted finger, so the test runs the real loop()
static bool readTouch(int32_t& x, int32_t& y) { x = fakeX; y = fakeY; return fakeOn; }
static bool bootDown() { return false; }                // the emulator reports it as held
#else
static bool readTouch(int32_t& x, int32_t& y) { return lcdp->getTouchRaw(&x, &y) > 0; }
static bool bootDown() { return !digitalRead(BOOT_BTN); }
#endif
#ifdef QEMU_TEST
#include "../sim/qemu_test.h"
#endif
void setup() {
  Serial.begin(115200); Serial.println("\nCYD-Hole " FW_VERSION);
  for (int p : {4, 16, 17}) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }   // RGB LED off (active low)
  pinMode(BOOT_BTN, INPUT_PULLUP); load();
  if (cfg.webpw.empty()) { static const char* a = "abcdefghjkmnpqrstuvwxyz23456789"; for (int i = 0; i < 8; i++) cfg.webpw += a[rnd() % 31]; platSave(); }
  strip = (uint16_t*)heap_caps_malloc(STRIP_PX * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); sendBuf = (uint16_t*)heap_caps_malloc(STRIP_PX * 2, MALLOC_CAP_DMA);
#if QEMU_TEST == 3
  displayTest();
#endif
  lcdFirstStart(); lcdType(cfg.panel, true);
  platSpeed(cfg.fast == 2); platDisplay();
  for (int s = 0; s < 2; s++) {
    esp_partition_mmap_handle_t h; part[s] = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x99, s ? "listb" : "lista");
    if (!part[s] || esp_partition_mmap(part[s], 0, SLOT_SIZE, ESP_PARTITION_MMAP_DATA, (const void**)&pmap[s], &h) != ESP_OK) { Serial.println("blocklist partition missing: flash the full image at 0x0"); for (;;) delay(1000); }
  }
  blInit(); statLoad(); Serial.printf("blocklist: %u domains, doubleclick.net %s\n", (unsigned)blCount(), blHas("doubleclick.net") ? "blocked" : "not blocked");
#ifdef QEMU_TEST
  qemuTest(); return;
#endif
  WiFi.persistent(false); WiFi.setHostname("cyd-hole"); WiFi.mode(WIFI_STA); WiFi.setSleep(false); WiFi.setAutoReconnect(true); WiFi.onEvent(onWifi);
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  xTaskCreatePinnedToCore([](void*) { dnsLoop(); }, "dns", 6000, nullptr, 6, nullptr, 1);
  xTaskCreatePinnedToCore([](void*) { dnsTcpLoop(); }, "dnstcp", 4096, nullptr, 3, nullptr, 0);
  xTaskCreatePinnedToCore([](void*) { webLoop(); }, "web", 6500, nullptr, 2, nullptr, 0);
  platConnect(); uiStart(); draw(); Serial.printf("ready, %u bytes free\n", (unsigned)ESP.getFreeHeap());
}
void loop() {
  static uint64_t lastDraw = 0, lastTouch = 0, btn = 0, lastGood = 0; static bool was = false, swallow = false, longDone = false; static int px, py;
  uint64_t now = nowMs(); int32_t x = 0, y = 0; bool t; { int32_t rx = 0, ry = 0; int mx, my; t = readTouch(rx, ry);
    if (uiCalibrating()) { bool d = uiCalibrating(); uiCalSample(t, rx, ry); lastTouch = now; swallow = true; was = false; if (d != uiCalibrating()) lastDraw = 0; t = t && uiCalibrating(); }
    else if (t && cfg.hasCal) { uiMapTouch(rx, ry, mx, my); x = mx; y = my; } else if (t) t = lcdp->getTouch(&x, &y); }
  if (uiCalibrating()) { static bool pt; if (pt != t) { pt = t; lastDraw = 0; } if (asleep) { asleep = false; lcdp->setBrightness(cfg.bright); } }
  if (t) { x = constrain(x, 0, SW - 1); y = constrain(y, 0, SH - 1); lastGood = now; lastTouch = now; } else if (was && now - lastGood < 40) { t = true; x = px; y = py; }  // debounce
  if (t && asleep) { asleep = false; swallow = true; lcdp->setBrightness(cfg.bright); }
  static uint32_t frameAt = 0; uint32_t us = micros(); float ms = std::min((us - frameAt) / 1000.f, 50.f); frameAt = us;
  bool dirty = false;
  if (!swallow && (t || was)) {   // while a touch is only held up by the debounce there is no new position to report
    bool fresh = !t || now == lastGood; if (t) { px = x; py = y; } if (fresh) uiTouch(t, px, py); dirty = true;
  }
  if (!t) swallow = false;   // after calibration or waking up, touch counts again once the finger has been lifted
  was = t && !swallow;
  if (uiTick(ms)) { dirty = true; lastTouch = now; }
  // BOOT button: each tap tries the next display mode (three colour variants, then the next display type), hold 3 s = calibrate touch
  if (bootDown()) { if (!btn) { btn = now; longDone = false; } else if (now - btn > 3000 && !longDone) { longDone = true; uiCalibrate(); lastDraw = 0; } }
  else if (btn) { if (!longDone && now - btn > 40) { cfg.colour = (cfg.colour + 1) & 3; if (cfg.colour) { platDisplay(); platSave(); } else platNextPanel(); lastDraw = 0; } btn = 0; }
  static int fs = 0; if (fs != fw.st) { fs = fw.st; lastDraw = 0; }
  if (fw.st >= FW_OFFER) { lastTouch = now; if (asleep) { asleep = false; lcdp->setBrightness(cfg.bright); } if (!uiCalibrating() || !cfg.hasCal) fwTick();   // a screen nobody can calibrate must still get its fix
    }
  static bool good = false; if (!good && now > 30000) { good = true; esp_ota_mark_app_valid_cancel_rollback(); }
  if (wst == WS_OK && now / 1000 > nextFw && fw.st == FW_IDLE && !upd.busy) platFwCheck(false);
  if (cfg.sleepMin && !asleep && now - lastTouch > cfg.sleepMin * 60000ull) { asleep = true; lcdp->setBrightness(0); }
  bool moving = uiScrolling(); if (!asleep && (dirty || now - lastDraw > 1000)) { static int b = 0; if (!dirty) band = b = b % G_BANDS + 1; draw(); lastDraw = nowMs(); }   // idle redraws also resend a part of the screen in turn, which clears any glitch without a hitch
  countFps(moving && !asleep);
  // Statistics: first after a minute, then every 5 (flash wears out), and not while someone is using the screen: erasing halts everything briefly.
  static uint64_t nextSave = 60000; if (now > nextSave && now - lastTouch > 3000 && fw.st < FW_OFFER) { statSave(); nextSave = now + 300000; }
  static uint64_t lastTry = 0;
  if (wst != WS_OK && !cfg.ssid.empty() && !scanReq && now - downSince > 20000 && now - lastTry > 30000) { lastTry = now; int keep = wst; WiFi.reconnect(); wst = keep; }
  if (wst == WS_OK && epochNow() && !upd.busy && fw.st == FW_IDLE && now / 1000 > nextUpd && now > 300000 && epochNow() - blBuilt() > 7 * 86400u) platUpdateLists();   // weekly
  static uint32_t next = 0; uint32_t n = micros(); next += 16667; if ((int32_t)(next - n) < 0 || next - n > 16667) next = n;   // 60 frames per second
  if (next - n > 1500) delay((next - n) / 1000); else delay(1);                    // always let other tasks run
  while ((int32_t)(next - micros()) > 0 && next - micros() < 1500) {}
}
