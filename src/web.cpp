// Small HTTP admin server. Everything needs the password shown on the device's Settings screen; changes also need
// a custom header so other websites can't trigger them through the browser.
#include "app.h"
#include "web_html.h"
#include <algorithm>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <unistd.h>
typedef std::string str;
static str b64(const str& s) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; str o;
  for (size_t i = 0; i < s.size(); i += 3) {
    uint32_t v = (uint8_t)s[i] << 16 | (i + 1 < s.size() ? (uint8_t)s[i + 1] << 8 : 0) | (i + 2 < s.size() ? (uint8_t)s[i + 2] : 0);
    o += t[v >> 18]; o += t[v >> 12 & 63]; o += i + 1 < s.size() ? t[v >> 6 & 63] : '='; o += i + 2 < s.size() ? t[v & 63] : '=';
  }
  return o;
}
static str js(const str& s) { str o = "\""; char t[8]; for (uint8_t c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (c < 32 || c == '<') { snprintf(t, 8, "\\u%04x", c); o += t; } else o += c; } return o + "\""; }
static str jarr(const std::vector<str>& v) { str o = "["; for (auto& s : v) { if (o.size() > 1) o += ','; o += js(s); } return o + "]"; }
static str unesc(const str& s) { str o; for (size_t i = 0; i < s.size(); i++) if (s[i] == '%' && i + 2 < s.size()) { o += (char)strtol(s.substr(i + 1, 2).c_str(), 0, 16); i += 2; } else o += s[i] == '+' ? ' ' : s[i]; return o; }
static str arg(const str& q, const char* k) {
  str key = str(k) + "="; size_t p = 0;
  while (p < q.size()) { size_t e = q.find('&', p); if (e == q.npos) e = q.size(); if (!q.compare(p, key.size(), key)) return unesc(q.substr(p + key.size(), e - p - key.size())); p = e + 1; }
  return "";
}
static str state() {
  Totals t = statTotals(); static Buck b[NBUCK]; statBuckets(b); str o; o.reserve(6000); auto n = [](long v) { return std::to_string(v); };
  o = "{\"total\":" + n(t.total) + ",\"blocked\":" + n(t.blocked) + ",\"cached\":" + n(t.cached) + ",\"domains\":" + n(blCount()) + ",\"off\":" + n(blockingLeft()) + ",\"b\":[";
  for (int i = 0; i < NBUCK; i++) { if (i) o += ','; o += "[" + n(b[i].total) + "," + n(b[i].blocked) + "]"; }
  std::vector<TopE> v;
  for (int k = 0; k < 2; k++) { statTop(v, !k, 10); o += k ? "],\"ta\":[" : "],\"tb\":["; for (size_t i = 0; i < v.size(); i++) { if (i) o += ','; o += "[" + js(v[i].dom) + "," + n(v[i].count) + "]"; } }
  Lock l(G);
  o += "],\"allow\":" + jarr(cfg.allow) + ",\"deny\":" + jarr(cfg.deny) + ",\"lists\":" + jarr(cfg.lists) + ",\"upd\":" + js(upd.busy ? "Updating: " + commas(upd.count) + " domains" : upd.msg) +
    ",\"us\":" + n(cfg.upstream) + ",\"cip\":" + js(cfg.custom ? ipStr(cfg.custom) : "") + ",\"ip\":" + js(ipStr(platIp())) + ",\"rssi\":" + n(platRssi()) + ",\"heap\":" + n(platHeap() / 1024) + ",\"up\":" + n(nowMs() / 3600000) + "}";
  return o;
}
static str logJson() {
  std::vector<LogE> v; statLog(v, false); str o = "["; o.reserve(v.size() * 90); char t[12];
  for (auto& e : v) { if (o.size() > 1) o += ','; o += "[" + js(clockStr(e.sec, true)) + "," + js(e.dom) + "," + js(ipStr(e.client) + " \xC2\xB7 " + typeName(e.type, t)) + "," + js(stName(e.st)) + (stBlocked(e.st) ? ",1]" : ",0]"); }
  return o + "]";
}
static bool parseIp(const str& s, uint32_t& ip) { unsigned a[4]; char x; if (sscanf(s.c_str(), "%u.%u.%u.%u%c", a, a + 1, a + 2, a + 3, &x) != 4) return false; uint8_t b[4]; for (int i = 0; i < 4; i++) { if (a[i] > 255) return false; b[i] = a[i]; } memcpy(&ip, b, 4); return ip != 0; }
static const char* act(const str& q, const str& body) {     // null = ok, else error text
  str c = arg(q, "cmd"), d = arg(q, "d"); int v = atoi(arg(q, "v").c_str());
  if (c == "enable") blockingEnable(); else if (c == "disable") blockingDisable(std::max(0, std::min(v, 86400)));
  else if (c == "allow" || c == "deny") {
    if (!cleanDomain(d)) return "That is not a valid domain name.";
    Lock l(G); auto &a = c == "allow" ? cfg.allow : cfg.deny, &o = c == "allow" ? cfg.deny : cfg.allow;
    if (!listAdd(a, d)) return "This list is full."; listDel(o, d); platSave();
  } else if (c == "unallow" || c == "undeny") { Lock l(G); listDel(c == "unallow" ? cfg.allow : cfg.deny, d); platSave(); }
  else if (c == "upstream") {
    uint32_t ip = 0; if (v < 0 || v >= UP_N) return "Unknown provider.";
    if (v == UP_CUSTOM && (!parseIp(arg(q, "ip"), ip) || ip == platIp())) return "Enter the IPv4 address of another DNS server.";
    Lock l(G); cfg.upstream = v; if (ip) cfg.custom = ip; platSave();
  } else if (c == "lists") {
    std::vector<str> n; str s; size_t tot = 0;
    for (char ch : body + "\n") if (isspace((uint8_t)ch)) { if (!s.empty()) { if (s.compare(0, 8, "https://") && s.compare(0, 7, "http://")) return "Each list must be an http:// or https:// address."; tot += s.size(); n.push_back(s); s.clear(); } } else s += ch;
    if (n.empty() || n.size() > 4 || tot > 1000) return "Enter 1 to 4 list addresses.";
    if (upd.busy) return "An update is already running."; { Lock l(G); cfg.lists = n; platSave(); } platUpdateLists();
  } else return "Unknown command.";
  dnsFlushCache(); return nullptr;
}
static bool sendAll(int s, const char* p, size_t n) {
  while (n) { fd_set f; FD_ZERO(&f); FD_SET(s, &f); timeval t = {4, 0}; if (select(s + 1, nullptr, &f, nullptr, &t) <= 0) return false; int k = send(s, p, std::min<size_t>(n, 1400), MSG_NOSIGNAL); if (k <= 0) return false; p += k; n -= k; }
  return true;
}
static void reply(int s, const char* code, const char* type, const char* p, size_t n, const char* extra = "") {
  char h[320]; int k = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nCache-Control: no-store\r\nX-Frame-Options: DENY\r\n%sConnection: close\r\n\r\n", code, type, (unsigned)n, extra);
  if (sendAll(s, h, k)) sendAll(s, p, n);
}
static void text(int s, const char* code, const char* m, const char* ex = "") { reply(s, code, "text/plain", m, strlen(m), ex); }
static str headerVal(const str& h, const char* name) {      // name lower-case, incl. colon
  size_t p = h.find("\r\n"), n = strlen(name);
  while (p != h.npos && p + 2 < h.size()) { p += 2; bool m = true; for (size_t i = 0; i < n && m; i++) m = p + i < h.size() && tolower((uint8_t)h[p + i]) == name[i]; size_t e = h.find("\r\n", p); if (m) { size_t b = p + n; while (h[b] == ' ') b++; return h.substr(b, e - b); } p = e; }
  return "";
}
static uint64_t lockTill = 0; static int badPw = 0;
static void handle(int s, const str& r, size_t hEnd) {
  str h = r.substr(0, hEnd + 2), auth = headerVal(h, "authorization:"); size_t a = h.find(' '), b = h.find(' ', a + 1);
  if (a == h.npos || b == h.npos) return text(s, "400 Bad Request", "Bad request");
  if (nowMs() < lockTill) return text(s, "429 Too Many Requests", "Too many wrong passwords. Wait a minute.");
  if (auth != "Basic " + b64("admin:" + cfg.webpw)) {
    if (!auth.empty() && ++badPw >= 10) { badPw = 0; lockTill = nowMs() + 60000; }
    return text(s, "401 Unauthorized", "Sign in as admin. The password is on the device under Settings.", "WWW-Authenticate: Basic realm=\"CYD-Hole\"\r\n");
  }
  badPw = 0; str m = h.substr(0, a), u = h.substr(a + 1, b - a - 1), q; size_t k = u.find('?'); if (k != u.npos) { q = u.substr(k + 1); u.resize(k); }
  if (m == "GET" && u == "/") return reply(s, "200 OK", "text/html; charset=utf-8", WEB_HTML, sizeof WEB_HTML - 1);
  if (m == "GET" && u == "/api/state") { str o = state(); return reply(s, "200 OK", "application/json", o.data(), o.size()); }
  if (m == "GET" && u == "/api/log") { str o = logJson(); return reply(s, "200 OK", "application/json", o.data(), o.size()); }
  if (m == "POST" && u == "/api/do") {
    if (headerVal(h, "x-cyd:") != "1") return text(s, "403 Forbidden", "Forbidden");
    const char* e = act(q, r.substr(hEnd + 4)); return text(s, e ? "400 Bad Request" : "200 OK", e ? e : "OK");
  }
  text(s, "404 Not Found", "Not found");
}
void webLoop() {
  int ls = socket(AF_INET, SOCK_STREAM, 0), on = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(WEB_PORT); a.sin_addr.s_addr = INADDR_ANY;
  while (bind(ls, (sockaddr*)&a, sizeof a) < 0) usleep(500000);
  listen(ls, 4); fcntl(ls, F_SETFL, O_NONBLOCK);
  struct Conn { int s = -1; uint64_t t = 0; str r; }; static Conn cs[4];
  for (;;) {
    fd_set f; FD_ZERO(&f); FD_SET(ls, &f); int mx = ls; for (auto& c : cs) if (c.s >= 0) { FD_SET(c.s, &f); mx = std::max(mx, c.s); }
    timeval t = {1, 0}; int n = select(mx + 1, &f, nullptr, nullptr, &t); uint64_t now = nowMs();
    if (n < 0) { usleep(50000); FD_ZERO(&f); }
    for (auto& c : cs) if (c.s >= 0) {
      bool done = now - c.t > 5000;
      if (FD_ISSET(c.s, &f)) {
        char b[512]; int k = recv(c.s, b, sizeof b, 0); if (k <= 0) done = true; else {
          c.r.append(b, k); size_t e = c.r.find("\r\n\r\n");
          if (e != c.r.npos) { size_t cl = strtoul(headerVal(c.r.substr(0, e + 2), "content-length:").c_str(), 0, 10); if (cl > 1500) done = true; else if (c.r.size() >= e + 4 + cl) { handle(c.s, c.r, e); done = true; } }
          else if (c.r.size() > 3000) done = true;
        }
      }
      if (done) { shutdown(c.s, SHUT_WR); close(c.s); c.s = -1; str().swap(c.r); }
    }
    if (n > 0 && FD_ISSET(ls, &f)) {
      int s = accept(ls, nullptr, nullptr); if (s < 0) continue;
      fcntl(s, F_SETFL, O_NONBLOCK); Conn* v = &cs[0]; for (auto& c : cs) { if (c.s < 0) { v = &c; break; } if (c.t < v->t) v = &c; }
      if (v->s >= 0) close(v->s); v->s = s; v->t = now; str().swap(v->r);
    }
  }
}
