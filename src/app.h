// Shared state and the small platform interface (implemented by main.cpp on the ESP32 and sim/sim.cpp on a PC).
#pragma once
#include <stdint.h>
#include <string.h>
#include <string>
#include <vector>
#include <mutex>
#define FW_VERSION "1.4.0"
#define FW_BASE "https://raw.githubusercontent.com/Jxkub0/CYD-Hole/HEAD/update/"   // latest.txt + firmware files
#define DEFAULT_LIST "https://raw.githubusercontent.com/StevenBlack/hosts/master/hosts"

// ---- configuration
struct Config {
  std::string ssid, pass, webpw;
  std::vector<std::string> allow, deny, lists;
  uint8_t upstream = 0;               // index into UPSTREAMS
  uint32_t custom = 0;                // custom upstream, network byte order
  uint8_t bright = 200, sleepMin = 0, panel = 0;
  int16_t tzMin = 0;
  uint8_t colour = 0;                 // bit 0 inverted, bit 1 red/blue swapped
  uint8_t theme = 0, font = 0;
  uint8_t rot = 0;                    // ROT_*
  uint8_t fast = 0;                   // display link: 0 = not asked yet, 1 = 40 MHz, 2 = 80 MHz (needed for a steady 60 fps)
  bool hasCal = false, calBoot = true, keepIp = false;
  float cal[6] = {0};                 // raw touch -> screen as in ROT_LAND
  uint32_t ip = 0, gw = 0, mask = 0;  // used when keepIp
  std::string fwTried;                // last version an update was started for
};
enum { ROT_LAND, ROT_LAND2, ROT_PORT, ROT_PORT2 };   // stored; 2 = upside down
extern Config cfg;
extern std::recursive_mutex G;        // guards cfg lists and stats
typedef std::lock_guard<std::recursive_mutex> Lock;
struct Upstream { const char* name; uint8_t a[4], b[4]; };
enum { UP_CLOUDFLARE, UP_QUAD9, UP_GOOGLE, UP_ROUTER, UP_CUSTOM, UP_N };
extern const Upstream UPSTREAMS[UP_N];
uint32_t upstreamIp(bool secondary);  // network byte order, 0 = none
bool listAdd(std::vector<std::string>& l, const std::string& d);
bool listDel(std::vector<std::string>& l, const std::string& d);
bool cleanDomain(std::string& d);     // lower-cases + validates
std::string ipStr(uint32_t ip);
std::string commas(uint32_t v);
bool isPrivateIp(uint32_t ip);

// ---- blocking switch
bool blockingOn();
int blockingLeft();                   // seconds until re-enable, -1 = indefinitely, 0 = on
void blockingDisable(int seconds);    // 0 = until re-enabled
void blockingEnable();

// ---- statistics
enum St : uint8_t { ST_FWD, ST_CACHE, ST_LIST, ST_DENY, ST_CNAME, ST_LOCAL };
inline bool stBlocked(uint8_t s) { return s == ST_LIST || s == ST_DENY || s == ST_CNAME; }
const char* stName(uint8_t s);
const char* typeName(uint16_t t, char* tmp);
const int DOMSZ = 80, NLOG = 60, NTOP = 48, NCLI = 24, NBUCK = 144;
struct LogE { uint32_t seq, sec, client; uint16_t type; uint8_t st; char dom[DOMSZ]; };
struct TopE { uint32_t h, count, err; char dom[DOMSZ]; };
struct CliE { uint32_t ip, count, blocked; };
struct Buck { uint32_t total, blocked; };
struct Totals { uint32_t total, blocked, cached; };
uint32_t statAdd(const char* dom, uint16_t type, uint32_t client, St st);
void statCnameBlocked(uint32_t seq, const char* dom);
Totals statTotals();
void statBuckets(Buck out[NBUCK]);                    // oldest first
void statLog(std::vector<LogE>& out, bool blockedOnly); // newest first
void statTop(std::vector<TopE>& out, bool blocked, size_t n);
void statClients(std::vector<CliE>& out, size_t n);
std::string clockStr(uint32_t epoch, bool secs);      // local clock text
void statLoad();                      // after blInit()
bool statSave();                      // false = nothing new to save
void statClear();                     // also wipes the saved copies

// ---- blocklist (blocklist.cpp)
void blInit();
bool blHas(const char* dom);
uint32_t blCount();
uint32_t blBuilt();
uint32_t blEnd(int slot);             // bytes of the slot in use
struct ListBuilder;
ListBuilder* lbNew();
bool lbFeed(ListBuilder*, const char* p, size_t n);   // false = list too large / flash error
void lbLineBreak(ListBuilder*);
bool lbCommit(ListBuilder*, uint32_t epoch);
uint32_t lbCount(ListBuilder*);
void lbFree(ListBuilder*);
struct UpdState { volatile bool busy = false; volatile uint32_t count = 0; std::string msg; };
extern UpdState upd;
// Firmware update. latest.txt: version / file name / size / sha256 / one line of notes.
enum { FW_IDLE, FW_CHECKING, FW_OFFER, FW_LOADING, FW_REBOOT };
struct FwState { volatile int st = FW_IDLE; volatile int pct = 0; uint64_t deadline = 0, snooze = 0; uint32_t size = 0; std::string ver, file, sha, notes, msg; };
extern FwState fw;
const int FW_WAIT = 60;               // seconds before an unanswered prompt installs by itself
bool fwParse(const std::string& manifest, bool manual);  // true = newer version is now on offer
int verCmp(const char* a, const char* b);
void fwTick();                        // starts the install when the countdown ends

// ---- services
void dnsLoop();     // never returns
void dnsTcpLoop();
void webLoop();
void dnsFlushCache();

// ---- UI
void uiFrame();                       // snapshot data for the next frame
void uiDraw();                        // record the picture (gfx.h), then gFlush() shows it
void uiTouch(bool down, int x, int y);
bool uiTick(float ms);                // advance scrolling momentum, true = moving
bool uiScrolling();
void uiStart();
void uiCalibrate();                   // start touch calibration
bool uiCalibrating();
void uiCalSample(bool down, int rawx, int rawy);
bool uiMapTouch(int rawx, int rawy, int& x, int& y);  // false = not calibrated

// ---- platform
uint64_t nowMs();
uint32_t epochNow();                  // 0 = unknown
uint32_t rnd();
void platSave();
uint32_t platIp();
uint32_t platGateway();
std::string platMac();
int platRssi();
uint32_t platHeap();
struct Net { std::string ssid; int rssi; bool lock; };
void platScan();
bool platScanDone(std::vector<Net>& out);
void platConnect();                   // uses cfg.ssid / cfg.pass
enum { WS_IDLE, WS_CONNECTING, WS_OK, WS_BADPASS, WS_NOTFOUND };
int platWifiState();
void platUpdateLists();
void platDisplay();                   // apply brightness / orientation / colours, sets SW and SH
void platFwCheck(bool manual);
void platFwInstall();
void platKeepIp(bool on);
void platRestart();
void platSpeed(bool fast);            // display link speed
int platFps();                        // during the last scroll, 0 = none yet
std::string platPanelName();
void platNextPanel();                 // switch to the other display chip
extern int DNS_PORT, WEB_PORT;
const uint32_t SLOT_SIZE = 0x98000, STAT_AREA = 0x10000;   // the end of each slot keeps copies of the statistics
const uint8_t* slotPtr(int slot);
bool slotRead(int slot, uint32_t off, void* p, uint32_t len);
bool slotErase(int slot, uint32_t off, uint32_t len);
bool slotWrite(int slot, uint32_t off, const void* p, uint32_t len);
