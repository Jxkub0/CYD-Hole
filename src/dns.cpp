// Asynchronous DNS forwarder with cache and blocking. One task, one listening socket, one upstream socket.
#include "app.h"
#include <atomic>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <unistd.h>
int UPSTREAM_PORT = 53;
static uint16_t rd16(const uint8_t* p) { return p[0] << 8 | p[1]; }
static void wr16(uint8_t* p, uint16_t v) { p[0] = v >> 8; p[1] = v; }
static uint32_t rd32(const uint8_t* p) { return (uint32_t)rd16(p) << 16 | rd16(p + 2); }
static void wr32(uint8_t* p, uint32_t v) { wr16(p, v >> 16); wr16(p + 2, v); }

struct Query { char name[256]; uint16_t type; int qend, len; uint8_t flags; uint64_t key; };
// Reads a (possibly compressed) name as lower-case text. Returns offset after it, or -1.
static int readName(const uint8_t* m, int len, int off, char* out) {
  int o = 0, end = -1, hops = 0;
  for (;;) {
    if (off >= len) return -1;
    uint8_t c = m[off];
    if ((c & 0xC0) == 0xC0) {
      if (off + 1 >= len || ++hops > 20) return -1;
      if (end < 0) end = off + 2;
      off = (c & 0x3F) << 8 | m[off + 1]; continue;
    }
    if (c & 0xC0) return -1;
    off++; if (!c) break;
    if (off + c > len || o + c + 1 > 254) return -1;
    if (o) out[o++] = '.';
    for (int i = 0; i < c; i++) { uint8_t x = tolower(m[off + i]); out[o++] = isalnum(x) || x == '-' || x == '_' ? x : '?'; }
    off += c;
  }
  out[o] = 0; return end < 0 ? off : end;
}
static int skipName(const uint8_t* m, int len, int off) {
  while (off < len) { uint8_t c = m[off]; if ((c & 0xC0) == 0xC0) return off + 2 <= len ? off + 2 : -1; if (!c) return off + 1; if (c & 0xC0) return -1; off += c + 1; }
  return -1;
}
static uint64_t hashQ(const uint8_t* m, int qend, uint8_t flags) {
  uint64_t h = 14695981039346656037ull ^ flags;
  for (int i = 12; i < qend; i++) h = (h ^ (i < qend - 4 ? tolower(m[i]) : m[i])) * 1099511628211ull;
  return h;
}
// Validates a client query and normalises EDNS (drops options such as cookies/client subnet, caps UDP size).
static bool parseQuery(uint8_t* m, int len, Query& q) {
  if (len < 17 || (m[2] & 0xF8) || rd16(m + 4) != 1 || rd16(m + 6) || rd16(m + 8)) return false;
  for (int o = 12; ; o += m[o] + 1) { if (o >= len || (m[o] & 0xC0)) return false; if (!m[o]) break; }
  int off = readName(m, len, 12, q.name); if (off < 0 || off + 4 > len) return false;
  q.type = rd16(m + off); q.qend = off + 4; q.flags = m[3] & 0x10 ? 1 : 0;
  int ar = rd16(m + 10); q.len = q.qend; wr16(m + 10, 0);
  if (ar && q.qend + 11 <= len && !m[q.qend] && rd16(m + q.qend + 1) == 41) {
    uint8_t* r = m + q.qend; if (rd16(r + 3) > 1232) wr16(r + 3, 1232);
    if (rd16(r + 3) < 512) wr16(r + 3, 512);
    wr16(r + 9, 0); q.len += 11; wr16(m + 10, 1); q.flags |= 2; if (r[7] & 0x80) q.flags |= 4;
  }
  q.key = hashQ(m, q.qend, q.flags); return true;
}
static bool inList(const std::vector<std::string>& l, const char* d) {
  size_t n = strlen(d);
  for (auto& s : l) if (n >= s.size() && !strcmp(d + n - s.size(), s.c_str()) && (n == s.size() || d[n - s.size() - 1] == '.')) return true;
  return false;
}
static int header(uint8_t* m, const Query& q, int rcode) { m[2] = 0x80 | (m[2] & 1); m[3] = 0x80 | rcode; memset(m + 6, 0, 6); return q.qend; }
static int answer(uint8_t* m, const Query& q, const uint8_t* ip, int n, uint32_t ttl) {
  int o = header(m, q, 0); if (!n) return o;
  wr16(m + 6, 1); uint8_t* p = m + o; wr16(p, 0xC00C); wr16(p + 2, q.type); wr16(p + 4, 1); wr32(p + 6, ttl); wr16(p + 10, n); memcpy(p + 12, ip, n);
  return o + 12 + n;
}
static int blocked(uint8_t* m, const Query& q) {
  static const uint8_t z[16] = {0};
  return answer(m, q, z, q.type == 1 ? 4 : q.type == 28 ? 16 : 0, 2);
}
static bool isAllowed(const char* d) { Lock l(G); return inList(cfg.allow, d); }
// Returns reply length when the query is answered here, 0 when it must go upstream. m needs 28 spare bytes.
static int decide(uint8_t* m, const Query& q, uint32_t client) {
  if (!strcmp(q.name, "cyd.hole")) { uint32_t ip = platIp(); statAdd(q.name, q.type, client, ST_LOCAL); return answer(m, q, (uint8_t*)&ip, q.type == 1 ? 4 : 0, 60); }
  size_t n = strlen(q.name);
  if (q.type == 12 && cfg.upstream != UP_ROUTER && n > 13 && !strcmp(q.name + n - 13, ".in-addr.arpa")) {
    unsigned a[4] = {0}; const char* p = q.name; int c = 0;
    while (c < 4 && isdigit((uint8_t)*p)) { a[c++] = strtoul(p, (char**)&p, 10); if (*p == '.') p++; }
    uint8_t b[4] = {0}; for (int i = 0; i < c; i++) b[i] = a[c - 1 - i];
    uint32_t ip; memcpy(&ip, b, 4);
    if (c >= 2 && isPrivateIp(ip)) { statAdd(q.name, q.type, client, ST_LOCAL); return header(m, q, 3); }  // keep LAN lookups off the internet
  }
  if (blockingOn()) {
    // Ask Firefox / iCloud Private Relay not to bypass this resolver (same signals Pi-hole sends).
    if (!strcmp(q.name, "use-application-dns.net") || !strcmp(q.name, "mask.icloud.com") || !strcmp(q.name, "mask-h2.icloud.com")) {
      statAdd(q.name, q.type, client, ST_LOCAL); return header(m, q, 3);
    }
    if (!isAllowed(q.name)) {
      bool deny; { Lock l(G); deny = inList(cfg.deny, q.name); }
      if (deny || blHas(q.name)) { statAdd(q.name, q.type, client, deny ? ST_DENY : ST_LIST); return blocked(m, q); }
    }
  }
  return 0;
}
// ---- cache
const int NCACHE = 40, CSZ = 440, NPEND = 64;
struct CacheE { uint64_t key, stored, exp; uint16_t len, qend; uint8_t d[CSZ]; };
static CacheE* cache; static std::atomic<bool> flushReq{false};
void dnsFlushCache() { flushReq = true; }
// Walks answer records. sub>0 ages TTLs. Returns min TTL or -1 if malformed. cn: CNAME target callback.
template <class F> static long walk(uint8_t* m, int len, int off, uint32_t sub, F cn) {
  int n = rd16(m + 6) + rd16(m + 8) + rd16(m + 10); long mn = 0x7FFFFFFF;
  while (n-- > 0) {
    off = skipName(m, len, off); if (off < 0 || off + 10 > len) return -1;
    uint16_t t = rd16(m + off), rl = rd16(m + off + 8); if (off + 10 + rl > len) return -1;
    if (t != 41) {
      uint32_t ttl = rd32(m + off + 4); if (ttl > 0x7FFFFFFF) ttl = 0;
      if (t == 6 && rl >= 22) { uint32_t neg = rd32(m + off + 10 + rl - 4); if (neg < ttl) ttl = neg; }
      if ((long)ttl < mn) mn = ttl;
      if (sub) wr32(m + off + 4, ttl > sub ? ttl - sub : 1);
      if (t == 5) cn(off + 10);
    }
    off += 10 + rl;
  }
  return mn;
}
static int cacheGet(uint8_t* m, const Query& q) {
  uint64_t n = nowMs();
  for (int i = 0; i < NCACHE; i++) { CacheE& c = cache[i];
    if (c.key != q.key || !c.len || n >= c.exp || c.qend != q.qend) continue;
    for (int j = 12; j < q.qend; j++) if (tolower(c.d[j]) != tolower(m[j])) return 0;
    uint8_t id0 = m[0], id1 = m[1], rdb = m[2] & 1; uint8_t qs[260]; memcpy(qs, m + 12, q.qend - 12);
    memcpy(m, c.d, c.len); m[0] = id0; m[1] = id1; m[2] = (m[2] & 0xFE) | rdb; memcpy(m + 12, qs, q.qend - 12);
    walk(m, c.len, q.qend, (n - c.stored) / 1000, [](int) {}); return c.len;
  }
  return 0;
}
static void cachePut(const uint8_t* m, int len, int qend, uint64_t key, long ttl) {
  if (len > CSZ || ttl <= 0 || ttl == 0x7FFFFFFF) return;
  uint8_t rc = m[3] & 15; if ((rc != 0 && rc != 3) || (m[2] & 2)) return;
  if (ttl > 3600) ttl = 3600;
  if (rc == 3 && ttl > 300) ttl = 300;
  int v = 0; for (int i = 0; i < NCACHE; i++) { if (cache[i].key == key) { v = i; break; } if (cache[i].exp < cache[v].exp) v = i; }
  CacheE& c = cache[v]; c.key = key; c.stored = nowMs(); c.exp = c.stored + ttl * 1000ull; c.len = len; c.qend = qend; memcpy(c.d, m, len);
}
struct Pend { uint64_t key, ts; sockaddr_in cl; uint32_t seq; uint16_t oid, nid; int16_t qend; uint8_t flags; bool used; };
static Pend pend[NPEND];
static int bindUdp(int port) {
  int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return s;
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = INADDR_ANY;
  if (bind(s, (sockaddr*)&a, sizeof a) < 0) { close(s); return -1; }
  fcntl(s, F_SETFL, O_NONBLOCK); return s;
}
void dnsLoop() {
  while (!(cache = (CacheE*)calloc(NCACHE, sizeof(CacheE)))) usleep(100000);
  static uint8_t m[1500]; int ls, us; bool sec = false; int fails = 0;
  while ((ls = bindUdp(DNS_PORT)) < 0) usleep(500000);
  while ((us = bindUdp(20000 + rnd() % 40000)) < 0) {}
  uint64_t sweep = 0;
  for (;;) {
    fd_set r; FD_ZERO(&r); FD_SET(ls, &r); FD_SET(us, &r); timeval tv = {0, 250000};
    int n = select((ls > us ? ls : us) + 1, &r, nullptr, nullptr, &tv);
    if (flushReq.exchange(false)) memset(cache, 0, NCACHE * sizeof(CacheE));
    uint64_t now = nowMs();
    if (now - sweep > 250) { sweep = now;
      for (auto& p : pend) if (p.used && now - p.ts > 3000) { p.used = false; if (++fails >= 2) { sec = !sec; fails = 0; } }
    }
    if (n <= 0) { if (n < 0) usleep(10000); continue; }
    sockaddr_in a; socklen_t al; int len;
    if (FD_ISSET(us, &r)) for (int k = 0; k < 8; k++) {
      al = sizeof a; if ((len = recvfrom(us, m, sizeof m, 0, (sockaddr*)&a, &al)) < 0) break;
      if (len < 17 || !(m[2] & 0x80) || a.sin_port != htons(UPSTREAM_PORT) || (a.sin_addr.s_addr != upstreamIp(false) && a.sin_addr.s_addr != upstreamIp(true))) continue;
      uint16_t id = rd16(m);
      for (auto& p : pend) if (p.used && p.nid == id && len >= p.qend && hashQ(m, p.qend, p.flags) == p.key) {
        p.used = false; fails = 0; wr16(m, p.oid); Query q; q.qend = p.qend;
        if (readName(m, len, 12, q.name) < 0) break;
        q.type = rd16(m + p.qend - 4); bool hit = false; char cn[256];
        // Trackers hidden behind a first-party CNAME.
        long ttl = walk(m, len, p.qend, 0, [&](int off) { if (!hit && readName(m, len, off, cn) >= 0 && blockingOn() && !isAllowed(cn)) { Lock l(G); hit = inList(cfg.deny, cn) || blHas(cn); } });
        if (hit && !isAllowed(q.name)) { statCnameBlocked(p.seq, q.name); len = blocked(m, q); }
        else cachePut(m, len, p.qend, p.key, ttl);
        sendto(ls, m, len, 0, (sockaddr*)&p.cl, sizeof p.cl); break;
      }
    }
    if (FD_ISSET(ls, &r)) for (int k = 0; k < 8; k++) {
      al = sizeof a; if ((len = recvfrom(ls, m, sizeof m, 0, (sockaddr*)&a, &al)) < 0) break;
      uint32_t cip = a.sin_addr.s_addr; Query q;
      if (!isPrivateIp(cip)) continue;                    // never act as an open resolver
      if (!parseQuery(m, len, q)) continue;
      if (!(len = decide(m, q, cip))) {
        if ((len = cacheGet(m, q))) statAdd(q.name, q.type, cip, ST_CACHE);
        else {
          int v = 0; for (int i = 0; i < NPEND; i++) { if (!pend[i].used) { v = i; break; } if (pend[i].ts < pend[v].ts) v = i; }
          Pend& p = pend[v]; p.key = q.key; p.ts = nowMs(); p.cl = a; p.oid = rd16(m); p.nid = rnd(); p.qend = q.qend; p.flags = q.flags; p.used = true;
          p.seq = statAdd(q.name, q.type, cip, ST_FWD); wr16(m, p.nid);
          sockaddr_in u = {}; u.sin_family = AF_INET; u.sin_port = htons(UPSTREAM_PORT); u.sin_addr.s_addr = upstreamIp(sec);
          if (u.sin_addr.s_addr && sendto(us, m, q.len, 0, (sockaddr*)&u, sizeof u) == q.len) continue;
          p.used = false; wr16(m, p.oid); len = header(m, q, 2);
        }
      }
      sendto(ls, m, len, 0, (sockaddr*)&a, sizeof a);
    }
  }
}
// ---- TCP fallback, used by clients when a UDP answer was truncated. One connection at a time.
static bool wait(int s, bool wr, int ms) { fd_set f; FD_ZERO(&f); FD_SET(s, &f); timeval t = {ms / 1000, ms % 1000 * 1000}; return select(s + 1, wr ? nullptr : &f, wr ? &f : nullptr, nullptr, &t) > 0; }
static bool recvAll(int s, uint8_t* p, int n, int ms) { while (n) { if (!wait(s, false, ms)) return false; int k = recv(s, p, n, 0); if (k <= 0) return false; p += k; n -= k; } return true; }
static bool sendAll(int s, const uint8_t* p, int n) { while (n) { if (!wait(s, true, 3000)) return false; int k = send(s, p, n, MSG_NOSIGNAL); if (k <= 0) return false; p += k; n -= k; } return true; }
void dnsTcpLoop() {
  int ls = socket(AF_INET, SOCK_STREAM, 0), on = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(DNS_PORT); a.sin_addr.s_addr = INADDR_ANY;
  while (bind(ls, (sockaddr*)&a, sizeof a) < 0) usleep(500000);
  listen(ls, 3); static uint8_t m[1024 + 2];
  for (;;) {
    socklen_t al = sizeof a; int c = accept(ls, (sockaddr*)&a, &al); if (c < 0) { usleep(100000); continue; }
    Query q; int n, u = -1; uint32_t cip = a.sin_addr.s_addr;
    if (isPrivateIp(cip) && recvAll(c, m, 2, 1500) && (n = rd16(m)) <= 700 && recvAll(c, m + 2, n, 1500) && parseQuery(m + 2, n, q)) {
      if ((n = decide(m + 2, q, cip))) { wr16(m, n); sendAll(c, m, n + 2); }
      else {
        statAdd(q.name, q.type, cip, ST_FWD); u = socket(AF_INET, SOCK_STREAM, 0); fcntl(u, F_SETFL, O_NONBLOCK);
        sockaddr_in d = {}; d.sin_family = AF_INET; d.sin_port = htons(UPSTREAM_PORT); d.sin_addr.s_addr = upstreamIp(false);
        connect(u, (sockaddr*)&d, sizeof d); wr16(m, q.len); int left;
        if (sendAll(u, m, q.len + 2) && recvAll(u, m, 2, 3000) && (left = rd16(m)) && sendAll(c, m, 2))
          while (left) { int k = left > 1024 ? 1024 : left; if (!recvAll(u, m, k, 3000) || !sendAll(c, m, k)) break; left -= k; }
      }
    }
    if (u >= 0) close(u);
    close(c);
  }
}
