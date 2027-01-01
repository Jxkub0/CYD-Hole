// On-target self test (loopback networking instead of the radio). Never part of the release image.
#include <lwip/sockets.h>
extern int UPSTREAM_PORT;
static void fakeUp(void*) {
  int s = socket(AF_INET, SOCK_DGRAM, 0); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(5300); bind(s, (sockaddr*)&a, sizeof a); static uint8_t m[600];
  for (;;) { socklen_t l = sizeof a; int n = recvfrom(s, m, 500, 0, (sockaddr*)&a, &l); if (n < 17) continue; m[2] |= 0x80; m[7] = 1; static const uint8_t r[] = {0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 90, 0, 4, 9, 8, 7, 6}; memcpy(m + n, r, 16); sendto(s, m, n + 16, 0, (sockaddr*)&a, l); }
}
static int ask(int s, const char* d) {   // last octet of the answer, -1 = none
  uint8_t m[600] = {1, 2, 1, 0, 0, 1}; int o = 12; const char* p = d;
  while (*p) { const char* e = strchr(p, '.'); int n = e ? e - p : strlen(p); m[o++] = n; memcpy(m + o, p, n); o += n; p += n + (e ? 1 : 0); }
  m[o++] = 0; m[o++] = 0; m[o++] = 1; m[o++] = 0; m[o++] = 1;
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(53); a.sin_addr.s_addr = inet_addr("127.0.0.1"); sendto(s, m, o, 0, (sockaddr*)&a, sizeof a);
  int n = recv(s, m, sizeof m, 0); return n < o + 16 ? -1 : m[n - 1];
}
static std::string http(const char* req) {
  int s = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(80); a.sin_addr.s_addr = inet_addr("127.0.0.1"); std::string o;
  if (!connect(s, (sockaddr*)&a, sizeof a)) { send(s, req, strlen(req), 0); char b[512]; int n; while ((n = recv(s, b, 512, 0)) > 0) { if (o.size() < 200) o.append(b, n); } } close(s); return o;
}
static int CK_quiet, CK_ok, CK_sock;
#define CK(n, c) Serial.printf("%s %s\n", (c) ? "PASS" : "FAIL", n)
#include <esp_image_format.h>
static uint32_t imgLen; static std::string imgSha; static bool badSha = true;
static uint32_t imageLen() { const esp_partition_t* r = esp_ota_get_running_partition(); esp_partition_pos_t p = {r->address, r->size}; esp_image_metadata_t m = {}; esp_image_get_metadata(&p, &m); return m.image_len; }
static void fakeWeb(void*) {   // serves this very image as "version 9.9.9"
  int ls = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(8000); bind(ls, (sockaddr*)&a, sizeof a); listen(ls, 2); static char b[4096];
  for (;;) {
    int c = accept(ls, nullptr, nullptr); int n = recv(c, b, 1000, 0); b[n > 0 ? n : 0] = 0; bool man = strstr(b, "latest.txt"); uint32_t imgLen = badSha ? 120000 : ::imgLen;
    std::string m = "9.9.9\nfw.bin\n" + std::to_string(imgLen) + "\n" + (badSha ? std::string(64, 'a') : imgSha) + "\nTest\n";
    n = sprintf(b, "HTTP/1.1 200 OK\r\nContent-Length: %u\r\n\r\n", man ? (unsigned)m.size() : (unsigned)imgLen); send(c, b, n, 0);
    if (man) send(c, m.data(), m.size(), 0); else for (uint32_t o = 0; o < imgLen; o += n) { n = std::min<uint32_t>(4096, imgLen - o); esp_partition_read(esp_ota_get_running_partition(), o, b, n); if (send(c, b, n, 0) <= 0) break; }
    shutdown(c, SHUT_WR); recv(c, b, 100, 0); close(c);
  }
}
static void otaTest() {
  imgLen = imageLen(); mbedtls_sha256_context c; mbedtls_sha256_init(&c); mbedtls_sha256_starts(&c, 0); static uint8_t b[4096], d[32]; char h[65];
  for (uint32_t o = 0, n; o < imgLen; o += n) { n = std::min<uint32_t>(4096, imgLen - o); esp_partition_read(esp_ota_get_running_partition(), o, b, n); mbedtls_sha256_update(&c, b, n); }
  mbedtls_sha256_finish(&c, d); for (int i = 0; i < 32; i++) sprintf(h + 2 * i, "%02x", d[i]); imgSha = h;
  fwBase = "http://127.0.0.1:8000/"; xTaskCreate(fakeWeb, "fweb", 4096, nullptr, 3, nullptr); delay(200); nv.putInt("t", 1); ask(CK_sock, "example.com"); ask(CK_sock, "www.google-analytics.com");
  platFwCheck(false); while (fw.st == FW_CHECKING) delay(20); CK("update offered", fw.st == FW_OFFER && fw.ver == "9.9.9");
  platFwInstall(); while (fw.st == FW_LOADING) delay(20); CK("corrupted update refused", fw.st == FW_IDLE && fw.msg == "Damaged download"); Serial.println(fw.msg.c_str());
  badSha = false; platFwCheck(false); while (fw.st == FW_CHECKING) delay(20); fw.deadline = nowMs() + 1500; draw(); fwTick(); CK("waits for the countdown", fw.st == FW_OFFER); uint32_t t0 = millis(); uint64_t n0 = nowMs(); delay(1600);
  Serial.printf("after a 1600 ms tick delay: clock moved %u ms, millis %u ms\n", (unsigned)(nowMs() - n0), (unsigned)(millis() - t0));
  while (nowMs() < fw.deadline) delay(10);   // the emulator's tick can run ahead of its clock
  fwTick(); CK("installs unattended", fw.st == FW_LOADING);
  while (fw.st == FW_LOADING) { delay(200); static uint32_t k; if (k++ % 10 == 0) Serial.printf("%d%% at %us\n", fw.pct, (unsigned)(nowMs() / 1000)); CK_quiet = ask(CK_sock, "www.google-analytics.com"); if (CK_quiet == 0) CK_ok++; } CK("blocking kept running during install", CK_ok > 3); Serial.printf("heap lowest %u, fw state %d %s\n", (unsigned)ESP.getMinFreeHeap(), fw.st, fw.msg.c_str());
}
static void qemuTest() {
  int stage = nv.getInt("t", 0); const char* run = esp_ota_get_running_partition()->label; Serial.printf("stage %d running %s\n", stage, run);
  if (stage == 1) { Totals x = statTotals(); CK("statistics survived the update", x.total >= 2 && x.blocked >= 1); CK("booted the new version", !strcmp(run, "app1")); CK("settings survived", cfg.fwTried == "9.9.9" && cfg.webpw == "k7m2p9xq"); nv.putInt("t", 2); delay(200); ESP.restart(); }   // restart before it is confirmed = simulated bad update
  if (stage == 2) { CK("unconfirmed version rolled back", !strcmp(run, "app0")); CK("failed version not auto-installed again", !fwParse("9.9.9\nfw.bin\n1300000\n" + std::string(64, 'a') + "\n", false) && fwParse("9.9.9\nfw.bin\n1300000\n" + std::string(64, 'a') + "\n", true)); Serial.println("TEST DONE"); for (;;) delay(1000); }
  Network.begin(); cfg.webpw = "k7m2p9xq"; cfg.ssid = "x"; cfg.upstream = UP_CUSTOM; cfg.custom = inet_addr("127.0.0.1"); UPSTREAM_PORT = 5300; wst = WS_OK; cfg.fast = 1;
  xTaskCreate(fakeUp, "fake", 4096, nullptr, 7, nullptr);
  xTaskCreatePinnedToCore([](void*) { dnsLoop(); }, "dns", 6000, nullptr, 6, nullptr, 1); xTaskCreatePinnedToCore([](void*) { dnsTcpLoop(); }, "dnstcp", 4096, nullptr, 3, nullptr, 0); xTaskCreatePinnedToCore([](void*) { webLoop(); }, "web", 6500, nullptr, 2, nullptr, 0);
  esp_ota_mark_app_valid_cancel_rollback(); delay(500); int s = CK_sock = socket(AF_INET, SOCK_DGRAM, 0); timeval tv = {3, 0}; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#if QEMU_TEST == 2
  uiStart(); otaTest(); for (;;) delay(1000);
#endif
#if QEMU_TEST == 5
  extern void uiDebug(char*); auto dbg = [](const char* w) { char b[160]; uiDebug(b); Serial.printf("  %s: %s\n", w, b); };
  // The real loop() with a scripted finger, from start-up calibration onwards.
  auto go_ = [](uint32_t ms) { uint64_t e = nowMs() + ms; while (nowMs() < e) loop(); };
  auto at = [](int x, int y) { fakeX = 300 + x * 11; fakeY = 250 + y * 14; };
  auto tap = [&](int x, int y) { at(x, y); fakeOn = true; go_(200); dbg("held"); fakeOn = false; go_(150); dbg("lifted"); };
  uint32_t lp = micros(); loop(); loop(); loop(); Serial.printf("loop takes %u us here\n", (unsigned)(micros() - lp) / 3);
  nextFw = 1u << 30; cfg.fast = 0; cfg.calBoot = true; uiStart(); go_(300);
  for (auto& p : {std::pair<int, int>{24, 24}, {296, 24}, {296, 216}, {24, 216}}) tap(p.first, p.second);
  CK("calibration finishes", cfg.hasCal && !uiCalibrating()); go_(300);
  { int mx = 0, my = 0; at(90, 180); uiMapTouch(fakeX, fakeY, mx, my); Serial.printf("finger 90,180 maps to %d,%d; rot %d SW %d fw %d wst %d fast %d\n", mx, my, cfg.rot, SW, fw.st, wst, cfg.fast); }
  tap(90, 180); CK("first tap after calibration works (keep 60 fps mode)", cfg.fast == 2);
  tap(20, 168); tap(90, 160); CK("menu and button work", blockingLeft() > 0); tap(180, 180); CK("blocking back on", !blockingLeft());
  tap(20, 216); at(180, 200); fakeOn = true; go_(60); for (int i = 1; i <= 12; i++) { at(180, 200 - i * 8); if (i == 6) { fakeOn = false; go_(20); fakeOn = true; } go_(17); } fakeOn = false; go_(60);
  CK("flick keeps gliding", uiScrolling()); go_(4000); CK("and stops", !uiScrolling()); Serial.printf("scroll rate in the emulator: %d fps\n", platFps());
  tap(20, 168); tap(90, 160); CK("taps work after scrolling", blockingLeft() > 0); tap(180, 180);
  uiCalibrate(); go_(21500); CK("untouched calibration skips itself", !uiCalibrating()); tap(20, 168); tap(90, 160); CK("taps work after that too", blockingLeft() > 0); tap(180, 180);
  std::string mf = "9.9.9\nfw.bin\n1300000\n" + std::string(64, 'a') + "\nTest\n"; fwBase = "http://127.0.0.1:9/";
  fwParse(mf, true); go_(300); tap(230, 180); CK("Not now", fw.st == FW_IDLE); fwParse(mf, true); go_(300); at(90, 180); fakeOn = true; go_(200); fakeOn = false; go_(60); CK("Update now", fw.st == FW_LOADING || !fw.msg.empty()); 
  Serial.printf("fw msg %s\n", fw.msg.c_str()); Serial.println("TEST DONE"); for (;;) delay(1000);
#endif
#if QEMU_TEST == 4
  // Counts instructions (emulator runs with 1 instruction = 1 clock tick of icount) for drawing without the time on the wire.
  for (int i = 0; i < 80; i++) { char d[40]; sprintf(d, "some%d.example%d.com", i, i * 7); statAdd(d, 1, 0x0A01A8C0, i % 3 ? ST_FWD : ST_LIST); }
  static uint32_t px; static const GfxOut nul = {[](int, int, int w, int h, const uint16_t*) { px += w * h; }, []() {}};
  cfg.calBoot = false; cfg.hasCal = true; uiStart(); int nv_[][2] = {{20, 72}, {20, 120}, {20, 216}};
  for (int r : {0, 2}) for (int p = 0; p < 3; p++) {
    cfg.rot = r; platDisplay(); auto fr = [&](bool all) { uiFrame(); uiDraw(); gFlush(nul, strip, sendBuf, all ? G_ALL : 0); }; fr(true); int x = r ? 48 * (p == 2 ? 4 : p + 1) + 20 : 20, y = r ? 300 : nv_[p][1]; uiTouch(true, x, y); fr(false); uiTouch(false, x, y); fr(true);
    uint32_t a = 0, b = 0, c = 0; uiTouch(true, 120, 200); const int N = 30; for (int i = 1; i <= N; i++) { uiTouch(true, 120, 200 - i * 4); uint32_t t0 = micros(); uiFrame(); uint32_t t1 = micros(); uiDraw(); uint32_t t2 = micros(); gFlush(nul, strip, sendBuf, 0); uint32_t t3 = micros(); a += t1 - t0; b += t2 - t1; c += t3 - t2; } uiTouch(false, 120, 80); while (uiTick(50)) {}
    Serial.printf("COST rot %d page %d: snapshot %u record %u render %u us, %u px\n", r, p, (unsigned)a / N, (unsigned)b / N, (unsigned)c / N, (unsigned)gStat.px);
  }
  { int32_t rx, ry; uint32_t t0 = micros(); for (int i = 0; i < 20; i++) lcdp->getTouchRaw(&rx, &ry); Serial.printf("COST touch read %u us\n", (unsigned)(micros() - t0) / 20); }
  Serial.println("TEST DONE"); for (;;) delay(1000);
#endif
  CK("forward", ask(s, "example.com") == 6); CK("cached", ask(s, "example.com") == 6 && statTotals().cached == 1); CK("block", ask(s, "www.google-analytics.com") == 0);
  bool ok = true; for (int i = 0; i < 300; i++) { char d[40]; sprintf(d, "h%d.example.org", i); ok &= ask(s, i % 3 ? d : "app-measurement.com") == (i % 3 ? 6 : 0); } CK("300 mixed queries", ok);
  uint32_t t = micros(); for (int i = 0; i < 1000; i++) blHas("a.b.example.com"); Serial.printf("lookup %u us (emulated)\n", (unsigned)(micros() - t) / 1000);
  uiStart(); int pg[][2] = {{20, 72}, {150, 80}, {250, 183}, {20, 120}, {280, 45}, {20, 168}, {90, 160}, {150, 180}, {20, 216}, {20, 24}};
  for (auto& p : pg) { draw(); uiTouch(true, p[0], p[1]); draw(); uiTouch(false, p[0], p[1]); draw(); } CK("all screens drawn", true);
  const char* au = "Authorization: Basic YWRtaW46azdtMnA5eHE=\r\n\r\n"; auto g = [&](const char* u) { return http((std::string("GET ") + u + " HTTP/1.1\r\n" + au).c_str()).compare(0, 12, "HTTP/1.1 200") == 0; };
  CK("web page", g("/")); CK("web state", g("/api/state")); CK("web log", g("/api/log")); CK("web login enforced", http("GET / HTTP/1.1\r\n\r\n").compare(0, 12, "HTTP/1.1 401") == 0);
  { Totals x = statTotals(); uint32_t t0 = millis(); bool sv = statSave(); Serial.printf("saving statistics takes %u ms here\n", (unsigned)(millis() - t0)); statLoad(); Totals y = statTotals(); std::vector<LogE> v; statLog(v, false); Serial.printf("stats: saved %d, before %u/%u, after %u/%u, log %u\n", sv, (unsigned)x.total, (unsigned)x.blocked, (unsigned)y.total, (unsigned)y.blocked, (unsigned)v.size()); CK("statistics saved and loaded from flash", sv && x.total > 300 && x.total == y.total && x.blocked == y.blocked && v.size() == (size_t)NLOG); CK("nothing new, nothing written", !statSave()); cfg.theme = 3; cfg.font = 2; platSave(); cfg.theme = cfg.font = 0; load(); CK("theme and font saved", cfg.theme == 3 && cfg.font == 2); }
  ListBuilder* b = lbNew(); char l[48]; ok = b; for (int i = 0; ok && i < 30000; i++) { int n = sprintf(l, "0.0.0.0 t%d.gen.test\n", i); ok = lbFeed(b, l, n); if (i == 15000) CK("still blocking during update", ask(s, "www.google-analytics.com") == 0); }
  ok = ok && lbCommit(b, 1800000000); if (b) lbFree(b); dnsFlushCache(); CK("new list written to flash", ok && blCount() == 30000 && blHas("t29999.gen.test") && !blHas("www.google-analytics.com")); blInit(); CK("new list found after restart", blCount() == 30000); { Totals x = statTotals(); statLoad(); CK("statistics outlive a list update", statTotals().total >= 300 && x.total >= 300); ask(s, "example.com"); CK("and save again next to it", statSave()); }
  cfg.allow = {"allowed.test"}; platSave(); cfg.allow.clear(); load(); CK("settings saved", cfg.allow.size() == 1 && cfg.custom == inet_addr("127.0.0.1"));
  for (const char* n : {"dns", "dnstcp", "web", "loopTask"}) Serial.printf("stack spare %s: %u bytes\n", n, (unsigned)uxTaskGetStackHighWaterMark(xTaskGetHandle(n)));
  Serial.printf("heap free %u, lowest %u, largest block %u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap()); Serial.println("TEST DONE"); for (;;) delay(1000);
}

#if QEMU_TEST == 3
// Prints everything sent to the display so sim/panel_model.py can play it into a model of the chip.
struct LogBus : lgfx::IBus {
  uint8_t dma[8192]; bool on = true;
  void hex(const uint8_t* p, uint32_t n) { if (!on) return; static char o[1030]; while (n) { uint32_t k = std::min<uint32_t>(n, 512); for (uint32_t i = 0; i < k; i++) { o[i * 2] = "0123456789abcdef"[p[i] >> 4]; o[i * 2 + 1] = "0123456789abcdef"[p[i] & 15]; } o[k * 2] = 0; Serial.printf("~D%s\n", o); p += k; n -= k; } }
  lgfx::bus_type_t busType() const override { return lgfx::bus_type_t::bus_spi; } bool init() override { return true; } void release() override {} void beginTransaction() override {} void endTransaction() override {} void wait() override {} bool busy() const override { return false; }
  void initDMA() override {} void addDMAQueue(const uint8_t* d, uint32_t n) override { hex(d, n); } void execDMAQueue() override {} uint8_t* getDMABuffer(uint32_t) override { return dma; } void flush() override {}
  bool writeCommand(uint32_t d, uint_fast8_t) override { Serial.printf("~C%02x\n", (unsigned)(d & 255)); return true; } void writeData(uint32_t d, uint_fast8_t b) override { hex((uint8_t*)&d, b / 8); }
  void writeDataRepeat(uint32_t d, uint_fast8_t b, uint32_t n) override { Serial.printf("~R%u %u %u\n", (unsigned)d, (unsigned)b, (unsigned)n); }
  void writePixels(lgfx::pixelcopy_t* pc, uint32_t n) override { int by = pc->dst_bits / 8; while (n) { uint32_t k = std::min<uint32_t>(n, 1024); pc->fp_copy(dma, 0, k, pc); hex(dma, k * by); n -= k; } }
  void writeBytes(const uint8_t* d, uint32_t n, bool, bool) override { hex(d, n); }
  void beginRead() override {} void endRead() override {} uint32_t readData(uint_fast8_t) override { return 0; } bool readBytes(uint8_t*, uint32_t, bool) override { return true; } void readPixels(void*, lgfx::pixelcopy_t*, uint32_t) override {}
};
static void platScanTest() { cfg.calBoot = true; uiStart(); }
static void draw();
struct OldLcd : lgfx::LGFX_Device { lgfx::Panel_ILI9341 old; void go(lgfx::IBus* b) { auto c = old.config(); c.pin_cs = 15; c.offset_rotation = 2; c.bus_shared = false; old.config(c); old.setBus(b); setPanel(&old); init(); } };
static void displayTest() {     // same panel class, options and calls as lcdFirstStart(), with the bus replaced
  auto b = new LogBus; cfg.ssid = "x"; platScanTest(); auto shot = [&](const char* n) { Serial.printf("~N%s\n", n); }; auto o = new OldLcd; lcdp = o; basePanel = &o->old;
  auto fresh = [&]() { o->go(b); panelType = PANEL_A; cfg.colour = 0; lcdTone(); };
  shot("1.1.0"); o->go(b); lcdp->setRotation(1); lcdp->invertDisplay(false); repaint = true; draw();
  static const char* rn[] = {"landscape", "landscape-flipped", "portrait", "portrait-flipped"};
  for (int r = 0; r < 4; r++) { shot(rn[r]); fresh(); cfg.rot = r; platDisplay(); draw(); }
  shot("C-portrait"); fresh(); cfg.rot = 2; platDisplay(); platNextPanel(); platNextPanel(); platNextPanel(); draw();
  shot("rotate-live-and-back"); fresh(); for (int r : {2, 3, 1, 0}) { cfg.rot = r; platDisplay(); draw(); }
  shot("boot-type-C"); fresh(); platDisplay(); platNextPanel(); platNextPanel(); platNextPanel(); draw();
  shot("boot-back-to-A"); fresh(); platDisplay(); platNextPanel(); platNextPanel(); platNextPanel(); platNextPanel(); draw();
  shot("end"); Serial.println("TEST DONE"); for (;;) delay(1000);
}
#endif
