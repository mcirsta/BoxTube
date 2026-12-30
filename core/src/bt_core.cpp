// BoxTube core: engine runtime, player cache with last-good fallback, TV session, media fetch.
// The player-cache and slim-player logic is the harness's (harness/native/main.cpp: player-slim, player-cache),
// without the measurement rows. Notes: report/notes-player-slicing.md.
#include "boxtube.h"
#include "bt_http.h"
#include "bt_secret.h"
#include "bt_chrome.h"
#include "bt_net.h"
#include "bt_sponsor.h"
#include "bt_sabr.h"
#include "../../harness/native/engine.h"
#include "../../harness/native/platform.h"
#include "../../harness/native/slicer.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <regex>
#include <string>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <ctime>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <curl/curl.h>
#include <vector>

namespace fs = std::filesystem;

// ---------------------------------------------------------------- host services for the engine adapter
struct bt_core {
  std::string root, data;
  std::recursive_mutex mu;   // video resolving and its tokens, one at a time (player files, PO token state, c->http)
  std::mutex stateMu;        // reading and writing the account and session files
  std::mutex renewMu;        // the web session's daily cookie renewal, once for every call
  std::unique_ptr<Net> net;  // every API request and picture (bt_net.h)
  std::string preparedPlayer; double preparedAt = 0;   // the player version read ahead (bt_prepare_playback; under mu)
  double potFailedAt = 0;   // when making a PO token last failed (plat_now_ms); 0: it did not
  bt_config cfg{};
  Http http;
  std::string accName, accHandle, accPhoto;   // bt_account_info
  int accChannel = 0;
  std::atomic<int> forceSabr{0};   // bt_force_sabr
  void log(const std::string& s) { if (cfg.log) cfg.log(cfg.log_user, s.c_str()); }
};
static bt_core* g_core = nullptr;
static thread_local std::string t_err;   // bt_last_error: per thread, since media fetches run on reader threads

static bool isAbs(const std::string& p) { return !p.empty() && (p[0] == '/' || p[0] == '\\' || (p.size() > 1 && p[1] == ':')); }
static std::string resolvePath(const std::string& p) { return isAbs(p) || !g_core ? p : g_core->root + "/" + p; }

void host_log(const std::string& s) { if (g_core) g_core->log("[js] " + s); }
double host_now() { return plat_now_ms(); }
double host_random() { return plat_random(); }
bool host_read(const std::string& path, std::string& out) {
  FILE* f = fopen(resolvePath(path).c_str(), "rb"); if (!f) return false;
  char buf[65536]; size_t n; out.clear();
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  fclose(f); return true;
}
bool host_write(const std::string& path, const std::string& text) {
  const std::string p = resolvePath(path);
  plat_mkdirs_for(p);
  FILE* f = fopen(p.c_str(), "wb"); if (!f) return false;
  bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
  return fclose(f) == 0 && ok;
}
static thread_local std::string t_httpBody;   // the last answer's body, for the engine on this thread
bool host_http(const std::string& method, const std::string& url, const std::string& headers, const std::string& body, std::string& meta, std::string& err) {
  if (!g_core) { err = "no core"; return false; }
  HttpRequest rq; rq.method = method; rq.url = url; rq.body = body;
  for (size_t i = 0; i < headers.size();) { size_t j = headers.find('\n', i); if (j == std::string::npos) j = headers.size(); if (j > i) rq.headers.push_back(headers.substr(i, j - i)); i = j + 1; }
  HttpResponse rs;
  if (!g_core->net->perform(rq, rs)) { err = rs.err; return false; }
  t_httpBody.swap(rs.body);
  meta = std::to_string(rs.status);
  for (const std::string& c : rs.setCookies) meta += "\n" + c;
  return true;
}
const std::string& host_http_body() { return t_httpBody; }
void harness_hang_abort() {   // watchdog: the engine ignored an interrupt for 4 s
  fputs("boxtube: script engine did not stop after an interrupt; terminating\n", stderr);
  plat_exit_now(3);
}

static std::string jstr(const std::string& s) {
  std::string o = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
    else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
    else o += (char)c;
  }
  return o + "\"";
}

// ---------------------------------------------------------------- runtime: engine + scripts + task loop
struct Runtime {
  Engine* e = nullptr;
  std::string err;
  ~Runtime() { destroy(); }
  // Stops scripts that run too long: any number of engines, each with its own deadline (engines run on several threads).
  // An engine that ignores the interrupt for 4 s ends the process, as nothing else can stop it.
  class Watchdog {
    struct Armed { Engine* e; double deadline; bool interrupted; };
    std::mutex mu; std::condition_variable cv; std::map<uint64_t, Armed> armed; uint64_t next = 1;
    void loop() {
      std::unique_lock<std::mutex> l(mu);
      for (;;) {
        double now = plat_now_ms(), soonest = now + 60000;
        for (auto& a : armed) {
          if (a.second.deadline <= now) {
            if (a.second.interrupted) harness_hang_abort();
            a.second.e->requestInterrupt(); a.second.interrupted = true; a.second.deadline = now + 4000;
          }
          if (a.second.deadline < soonest) soonest = a.second.deadline;
        }
        cv.wait_for(l, std::chrono::milliseconds((long long)(soonest - now) + 1));
      }
    }
   public:
    Watchdog() { std::thread([this] { loop(); }).detach(); }
    uint64_t arm(Engine* e, double ms) { std::lock_guard<std::mutex> l(mu); armed[next] = {e, plat_now_ms() + ms, false}; cv.notify_all(); return next++; }
    void disarm(uint64_t id) { std::lock_guard<std::mutex> l(mu); armed.erase(id); }
  };
  static Watchdog& watchdog() { static Watchdog* w = new Watchdog; return *w; }   // never destroyed: its thread runs to the end
  bool boot(const std::vector<std::string>& scripts) {
    destroy();
    e = createEngine();
    EngineOptions opt;
    if (!e->init(opt, err)) return false;
    for (const std::string& s : scripts) {
      std::string src, out;
      if (!host_read(s, src)) { err = "cannot read " + s; return false; }
      if (!e->eval(src, s, out, err)) { err = s + ": " + err; return false; }
    }
    return true;
  }
  bool run(const std::string& expr, std::string& value, double timeoutMs = 120000) {
    if (!e) { err = "no engine"; return false; }
    std::string out;
    double t0 = plat_now_ms();
    const uint64_t dog = watchdog().arm(e, timeoutMs);
    bool ok = e->eval("__run(function(){ return " + expr + "; })", "task", out, err);
    while (ok) {
      e->pumpJobs();
      std::string wait, st;
      if (!e->eval("__timers_run()", "timers", wait, err)) { ok = false; break; }
      e->pumpJobs();
      if (!e->eval("__op_state()", "state", st, err)) { ok = false; break; }
      if (st.size() && st[0] == 'V') { value = st.substr(1); break; }
      if (st.size() && st[0] == 'E') { err = st.substr(1); ok = false; break; }
      if (plat_now_ms() - t0 > timeoutMs) { err = "timeout waiting for async task"; ok = false; break; }
      double w = atof(wait.c_str());
      double s = w < 0 ? 2 : (w > 20 ? 20 : w);
      if (s > 0) plat_sleep_ms(s);
    }
    watchdog().disarm(dog);
    if (!ok && e->supportsInterrupt()) e->clearInterrupt();
    return ok;
  }
  void destroy() { delete e; e = nullptr; }
};
static bool useAccount(bt_core* c, Runtime& rt);   // the signed-in account, if any (below)
static bool useWebAccount(bt_core* c, Runtime& rt);
static bool saveWebAccount(bt_core* c, Runtime& rt);
static void renewWebIfDue(bt_core* c, Runtime& rt);
extern "C" int bt_web_signed_in(bt_core* c);
static std::string accountFile(bt_core* c);
static std::string jsonField(const std::string& json, const std::string& key);
extern "C" int bt_signed_in(bt_core* c);

static const std::vector<std::string> CORE_JS = {"harness/js/shim.js", "harness/js/driver.js"};
static const std::vector<std::string> SESSION_JS = {"harness/js/shim.js", "harness/js/driver.js", "core/js/session.js", "core/js/web.js", "core/js/tv.js", "core/js/account.js"};
static const std::vector<std::string> BG_JS = {"harness/js/shim.js", "harness/js/dom-data.js", "harness/js/dom-ifaces.js", "harness/js/dom.js", "harness/js/driver.js", "core/js/pot.js"};
static const char* SIG_IN_EXPR = "(function(){var s='';for(var i=0;i<0x6b;i++)s+=String.fromCharCode(i);return s})()";
static const char* PROBE_N = "yt_solve('n','rYKKd90cGmViBQaX')";

// ---------------------------------------------------------------- slim player: scan -> lazy -> record -> slim
// alsoRecord: extra "yt_solve(...)" expressions to run while recording (the challenges a slim file failed on).
static bool buildSlim(const std::string& playerFile, const std::string& prefix, const std::string& alsoRecord, std::string& err) {
  std::string src;
  if (!host_read(playerFile, src)) { err = "cannot read " + playerFile; return false; }
  Slicer sl;
  if (!sl.scan(src, err, true)) return false;
  if (!host_write(prefix + ".lazy.js", sl.lazy())) { err = "cannot write " + prefix + ".lazy.js"; return false; }
  const std::string load = "yt_load_plain(" + jstr(prefix + ".lazy.js") + ")";
  std::vector<int> used;
  {
    Runtime rt; std::string v;
    if (!rt.boot(CORE_JS)) { err = rt.err; return false; }
    if (!rt.run(load, v)) { err = "lazy player: " + rt.err; return false; }
    // Entry check (driver.js yt_entry_check): the first candidate normally passes. Otherwise try the others, each in
    // a clean engine, and rebuild the lazy file around the winner. If none passes, a strict-rule answer is kept.
    auto check = [&](Runtime& r, size_t i) { std::string o; if (!r.run("yt_entry_check(" + jstr(sl.candidates[i].call) + "," + jstr(sl.candidates[i].setup) + ")", o)) o = "no: " + r.err; return o; };
    const size_t n = sl.candidates.size(); size_t win = 0;
    const std::string firstWhy = check(rt, 0); bool pass = firstWhy == "ok";
    if (!pass) {
      rt.destroy();   // one engine at a time
      for (size_t i = 1; !pass && i < n; i++) {
        Runtime t;
        if (t.boot(CORE_JS) && t.run(load, v) && check(t, i) == "ok") { win = i; pass = true; }
      }
      bool up = true;
      if (pass) { sl.useCandidate(win); up = host_write(prefix + ".lazy.js", sl.lazy()); }
      up = up && rt.boot(CORE_JS) && rt.run(load, v);
      if (!up) { err = "could not reload the lazy player: " + rt.err; return false; }
      if (pass) pass = check(rt, win) == "ok";
    }
    const bool strictFirst = sl.candidates[0].how.compare(0, 5, "loose") != 0;
    if (!pass && !strictFirst) { err = "no entry candidate passed the behaviour check; first: " + firstWhy; return false; }
    if (!rt.run(std::string("(") + PROBE_N + ",yt_solve('sig'," + SIG_IN_EXPR + ")," + (alsoRecord.empty() ? "" : alsoRecord + ",") + "yt_lazy().used.join(','))", v)) { err = "record: " + rt.err; return false; }
    for (size_t i = 0; i < v.size();) { size_t j = v.find(',', i); if (j == std::string::npos) j = v.size(); used.push_back(atoi(v.substr(i, j - i).c_str())); i = j + 1; }
  }
  if (!host_write(prefix + ".slim.js", sl.slim(used))) { err = "cannot write " + prefix + ".slim.js"; return false; }
  // verify in a fresh engine
  Runtime rt; std::string v;
  if (!rt.boot(CORE_JS)) { err = rt.err; return false; }
  if (!rt.run("yt_load_plain(" + jstr(prefix + ".slim.js") + ")", v) || !rt.run(PROBE_N, v) || !rt.run(std::string("yt_solve('sig',") + SIG_IN_EXPR + ")", v) ||
      (!alsoRecord.empty() && !rt.run("(" + alsoRecord + ",'')", v))) { err = "slim player failed its check: " + rt.err; return false; }
  return true;
}

// ---------------------------------------------------------------- player cache: good / bad lists (state.txt)
static const size_t CACHE_KEEP = 3;
struct CacheState {
  struct Good { std::string id, sts; }; struct Bad { std::string id, why; };
  std::vector<Good> good; std::vector<Bad> bad; std::string path;
  void load(const std::string& dir) {
    good.clear(); bad.clear();
    path = dir + "/state.txt"; std::string t; if (!host_read(path, t)) return;
    for (size_t i = 0; i < t.size();) {
      size_t j = t.find('\n', i); if (j == std::string::npos) j = t.size();
      std::string line = t.substr(i, j - i); i = j + 1;
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      size_t a = line.find(' '), b = a == std::string::npos ? a : line.find(' ', a + 1);
      if (a == std::string::npos) continue;
      std::string kind = line.substr(0, a), id = line.substr(a + 1, b == std::string::npos ? b : b - a - 1), rest = b == std::string::npos ? "" : line.substr(b + 1);
      if (kind == "good" && !rest.empty()) good.push_back({id, rest}); else if (kind == "bad") bad.push_back({id, rest});
    }
  }
  bool save() const {
    std::string t; for (const Good& g : good) t += "good " + g.id + " " + g.sts + "\n"; for (const Bad& b : bad) t += "bad " + b.id + " " + b.why + "\n";
    return host_write(path, t);
  }
  const Good* findGood(const std::string& id) const { for (const Good& g : good) if (g.id == id) return &g; return nullptr; }
  const Bad* findBad(const std::string& id) const { for (const Bad& b : bad) if (b.id == id) return &b; return nullptr; }
  void dropGood(const std::string& id) { for (size_t i = 0; i < good.size(); i++) if (good[i].id == id) { good.erase(good.begin() + i); return; } }
  void dropBad(const std::string& id) { for (size_t i = 0; i < bad.size(); i++) if (bad[i].id == id) { bad.erase(bad.begin() + i); return; } }
  void markGood(const std::string& id, const std::string& sts) { dropGood(id); dropBad(id); good.insert(good.begin(), {id, sts}); if (good.size() > CACHE_KEEP) good.resize(CACHE_KEEP); }
  void markBad(const std::string& id, std::string why) {
    for (char& c : why) if (c == '\n' || c == '\r') c = ' ';
    if (why.size() > 300) why.resize(300);
    dropGood(id); dropBad(id); bad.insert(bad.begin(), {id, why}); if (bad.size() > 8) bad.resize(8);
  }
};
// signatureTimestamp:20793 / sts:20793 in the player source ("" if absent)
static std::string playerSts(const std::string& src) {
  for (const char* key : {"signatureTimestamp", "sts"}) {
    const size_t n = strlen(key);
    for (size_t p = src.find(key); p != std::string::npos; p = src.find(key, p + 1)) {
      if (p > 0 && (isalnum((unsigned char)src[p - 1]) || src[p - 1] == '_' || src[p - 1] == '$')) continue;
      size_t q = p + n; while (q < src.size() && src[q] == ' ') q++;
      if (q >= src.size() || src[q] != ':') continue;
      q++; while (q < src.size() && src[q] == ' ') q++;
      size_t e = q; while (e < src.size() && isdigit((unsigned char)src[e])) e++;
      if (e - q >= 5 && e - q <= 8) return src.substr(q, e - q);
    }
  }
  return "";
}

struct PlayerUse { std::string key, sts, slim, source; };   // key = "<player id>-<variant>"

struct Players {
  bt_core* c; std::string dir; CacheState st;
  explicit Players(bt_core* core) : c(core), dir(core->data + "/players") { st.load(dir); }
  std::string prefix(const std::string& key) const { return dir + "/" + key; }
  // Remove files of versions that are no longer on the good list (the harness could not delete files).
  void cleanup() {
    std::error_code ec;
    for (const fs::directory_entry& e : fs::directory_iterator(dir, ec)) {
      const std::string name = e.path().filename().string();
      if (name == "state.txt") continue;
      const std::string key = name.substr(0, name.find('.'));
      if (!st.findGood(key)) fs::remove(e.path(), ec);
    }
  }
  bool download(const std::string& id, const std::string& variantPath, const std::string& file, std::string& why) {
    HttpRequest rq; rq.url = "https://www.youtube.com/s/player/" + id + "/" + variantPath; rq.timeoutSec = 120;
    HttpResponse rs;
    if (!c->http.perform(rq, rs)) { why = "player download: " + rs.err; return false; }
    if (rs.status != 200 || rs.body.size() < 100000) { why = "player download: HTTP " + std::to_string(rs.status) + ", " + std::to_string(rs.body.size()) + " bytes"; return false; }
    if (!host_write(file, rs.body)) { why = "cannot write " + file; return false; }
    return true;
  }
  // (Re)build the slim file of a version from its player file, downloading it if needed. alsoRecord as in buildSlim.
  bool build(const std::string& id, const std::string& variantPath, const std::string& key, const std::string& alsoRecord, PlayerUse& out, std::string& why) {
    const std::string file = prefix(key) + ".js";
    std::string src;
    if (!host_read(file, src) || src.size() < 100000) { if (!download(id, variantPath, file, why)) return false; if (!host_read(file, src)) { why = "cannot read " + file; return false; } }
    const std::string sts = playerSts(src); src.clear(); src.shrink_to_fit();
    if (sts.empty()) { why = "no signature timestamp in the player file"; return false; }
    c->log("building the slim player for " + key);
    if (!buildSlim(file, prefix(key), alsoRecord, why)) { why = "build failed: " + why; return false; }
    st.markGood(key, sts); st.save(); cleanup();
    out = {key, sts, prefix(key) + ".slim.js", "built"};
    return true;
  }
  // The wanted version: from the cache, or built. A version on the bad list is not retried here.
  bool want(const std::string& id, const std::string& variantPath, const std::string& variant, PlayerUse& out, std::string& why) {
    const std::string key = id + "-" + variant;
    if (const CacheState::Bad* b = st.findBad(key)) { why = "known bad: " + b->why; return false; }
    if (const CacheState::Good* g = st.findGood(key)) {
      std::error_code ec;
      if (fs::exists(prefix(key) + ".slim.js", ec)) { out = {key, g->sts, prefix(key) + ".slim.js", "cached"}; return true; }
    }
    if (build(id, variantPath, key, "", out, why)) return true;
    st.markBad(key, why); st.save();
    return false;
  }
  void demote(const std::string& key, const std::string& why) { st.markBad(key, why); st.save(); }
  // Newest other good version of the same player build.
  bool fallback(const std::string& variant, const std::string& exceptKey, PlayerUse& out) {
    const std::string tail = "-" + variant;
    for (const CacheState::Good& g : st.good) {
      if (g.id == exceptKey || g.id.size() <= tail.size() || g.id.compare(g.id.size() - tail.size(), tail.size(), tail) != 0) continue;
      std::error_code ec;
      if (!fs::exists(prefix(g.id) + ".slim.js", ec)) continue;
      out = {g.id, g.sts, prefix(g.id) + ".slim.js", "fallback"};
      return true;
    }
    return false;
  }
};

// ---------------------------------------------------------------- video
struct FormatRec { std::string mime, codecs, quality, url, lang, trackName; bt_format f{}; bool muxed = false;
                   std::string lmt, xtags; };   // for SABR: how the server names the format
struct CaptionRec { std::string lang, name, url; bt_caption c{}; };
struct bt_video {
  std::vector<std::pair<std::string, std::string>> fields;
  std::vector<FormatRec> formats;
  std::vector<CaptionRec> captions;
  double resolvedAtMs = 0;
  std::string clientKey, visitor;   // for a PO token made on demand (bt_fetch)
  std::string pot;                  // token attached to the URLs ("" = none)
  std::string reportPlayback, reportWatchtime, cookie, cpn;   // viewing reports
  std::string auth;                 // "Bearer <token>" when resolved signed in: the reports then go to the account's history
  // Signed in only in the browser, the video is resolved logged out: the reports go where the web player would send
  // them for the account (bt_web_tracking), asked for once, at the first report.
  bool webAsked = false;
  std::string webPlayback, webWatchtime, webCookie, webUa;
  const std::string* field(const char* k) const { for (auto& p : fields) if (p.first == k) return &p.second; return nullptr; }
};

static std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> o; size_t i = 0;
  for (;;) { size_t j = s.find(sep, i); if (j == std::string::npos) { o.push_back(s.substr(i)); break; } o.push_back(s.substr(i, j - i)); i = j + 1; }
  return o;
}
static bool parseVideo(const std::string& text, bt_video& v) {
  for (const std::string& line : split(text, '\n')) {
    std::vector<std::string> p = split(line, '\t');
    if (p.size() >= 3 && p[0] == "v") v.fields.push_back({p[1], p[2]});
    else if (p.size() >= 3 && p[0] == "r") (p[1] == "playback" ? v.reportPlayback : p[1] == "watchtime" ? v.reportWatchtime : v.cookie) = p[2];
    else if (p.size() >= 14 && p[0] == "f") {
      FormatRec r; r.mime = p[2]; r.codecs = p[3]; r.quality = p[11]; r.muxed = p[12] == "1"; r.url = p[13];
      r.f.itag = atoi(p[1].c_str()); r.f.width = atoi(p[4].c_str()); r.f.height = atoi(p[5].c_str()); r.f.fps = atoi(p[6].c_str());
      r.f.bitrate = atoll(p[7].c_str()); r.f.content_length = atoll(p[8].c_str()); r.f.audio_sample_rate = atoi(p[9].c_str()); r.f.audio_channels = atoi(p[10].c_str());
      if (p.size() >= 17) { r.f.audio_track = atoi(p[14].c_str()); r.lang = p[15]; r.trackName = p[16]; }
      if (p.size() >= 19) { r.lmt = p[17]; r.xtags = p[18]; }
      v.formats.push_back(std::move(r));
    } else if (p.size() >= 5 && p[0] == "s") {
      CaptionRec r; r.lang = p[1]; r.name = p[2]; r.c.automatic = atoi(p[3].c_str()); r.url = p[4];
      v.captions.push_back(std::move(r));
    }
  }
  for (CaptionRec& r : v.captions) { r.c.language = r.lang.c_str(); r.c.name = r.name.c_str(); r.c.url = r.url.c_str(); }
  for (FormatRec& r : v.formats) { r.f.mime = r.mime.c_str(); r.f.codecs = r.codecs.c_str(); r.f.quality = r.quality.c_str(); r.f.url = r.url.c_str(); r.f.audio_language = r.lang.c_str(); r.f.audio_track_name = r.trackName.c_str(); }
  return !v.formats.empty();
}

// ---------------------------------------------------------------- TV PO token
// One attestation (jnn Create -> BotGuard snapshot -> GenerateIT) gives a minter; the token is minted for the
// session's visitor data (the binding TV accepted, report/notes-acceptance.md). The grade is the integrity token's
// decoded length: over 64 bytes, take a fresh challenge (up to four, keeping the best). Runs in its own runtime.
struct PotInfo { std::string visitor, pot; long long at = 0, ttl = 0; int itBytes = 0; };
static bool loadPot(const std::string& file, PotInfo& p) {
  std::string t; if (!host_read(file, t)) return false;
  std::vector<std::string> l; size_t i = 0;
  while (i <= t.size()) { size_t j = t.find('\n', i); if (j == std::string::npos) j = t.size(); l.push_back(t.substr(i, j - i)); i = j + 1; }
  if (l.size() < 5 || l[0].empty() || l[1].empty()) return false;
  p.visitor = l[0]; p.pot = l[1]; p.at = atoll(l[2].c_str()); p.ttl = atoll(l[3].c_str()); p.itBytes = atoi(l[4].c_str());
  return true;
}
static bool mintPot(bt_core* c, const std::string& binding, PotInfo& best, std::string& err) {
  const std::string dir = c->data + "/bg";
  best = PotInfo();
  for (int attempt = 1; attempt <= 4 && !(best.itBytes && best.itBytes <= 64); attempt++) {
    Runtime rt; std::string interp, snap, v;
    const double t0 = plat_now_ms();
    if (!rt.boot(BG_JS)) { err = "engine: " + rt.err; return false; }
    if (!rt.run("bt_pot_challenge(" + jstr(dir) + ")", interp)) { err = rt.err; continue; }
    if (!rt.run("bg_load(" + jstr(interp) + ")", v) || !rt.run("bg_init(" + jstr(dir + "/challenge.json") + ")", v) || !rt.run("bg_snapshot()", snap)) { err = "BotGuard: " + rt.err; continue; }
    if (!rt.run("bt_pot_it(" + jstr(snap) + ")", v)) { err = rt.err; continue; }
    std::vector<std::string> p; { size_t i = 0; while (i <= v.size()) { size_t j = v.find('\n', i); if (j == std::string::npos) j = v.size(); p.push_back(v.substr(i, j - i)); i = j + 1; } }
    if (p.size() < 3) { err = "unexpected integrity token answer"; continue; }
    std::string pot;
    if (!rt.run("bg_minter(" + jstr(p[0]) + ")", v) || !rt.run("bg_mint(" + jstr(binding) + ")", pot) || pot.empty()) { err = "mint: " + rt.err; continue; }
    const int bytes = atoi(p[2].c_str());
    c->log("PO token attempt " + std::to_string(attempt) + ": integrity token " + std::to_string(bytes) + " bytes, " + std::to_string((int)(plat_now_ms() - t0)) + " ms");
    if (!best.itBytes || bytes < best.itBytes) { best.visitor = binding; best.pot = pot; best.at = (long long)time(nullptr); best.ttl = atoll(p[1].c_str()); best.itBytes = bytes; }
  }
  if (!best.itBytes) return false;
  err.clear();
  return true;
}
// The token for this session: the saved one while it is fresh, else a new one.
// fresh: mint a new one even if the saved one is fresh (the server did not take it).
static std::string sessionPot(bt_core* c, const std::string& clientKey, const std::string& visitor, std::string& state, int& itBytes, bool mayMint = true, bool fresh = false) {
  const std::string file = c->data + "/pot-" + clientKey + ".txt";
  PotInfo p;
  if (!fresh && loadPot(file, p) && p.visitor == visitor) {
    const long long age = (long long)time(nullptr) - p.at, limit = p.ttl > 0 && p.ttl / 2 < 6 * 3600 ? p.ttl / 2 : 6 * 3600;
    if (age >= 0 && age < limit) { state = "cached"; itBytes = p.itBytes; return p.pot; }
  }
  if (!mayMint) { state = "none"; return ""; }
  std::string err; const double t0 = plat_now_ms();
  if (!mintPot(c, visitor, p, err)) { state = "failed: " + err.substr(0, err.find('\n')); c->log("PO token: " + state); return ""; }
  host_write(file, p.visitor + "\n" + p.pot + "\n" + std::to_string(p.at) + "\n" + std::to_string(p.ttl) + "\n" + std::to_string(p.itBytes) + "\n");
  c->log("PO token minted in " + std::to_string((int)(plat_now_ms() - t0)) + " ms (integrity token " + std::to_string(p.itBytes) + " bytes, ttl " + std::to_string(p.ttl) + " s)");
  state = "minted"; itBytes = p.itBytes;
  return p.pot;
}

// ---------------------------------------------------------------- C API
extern "C" {

bt_core* bt_open(const bt_config* cfg) {
  if (!cfg || !cfg->root_dir || !cfg->data_dir || g_core) return nullptr;
  bt_core* c = new bt_core();
  c->cfg = *cfg; c->root = cfg->root_dir; c->data = cfg->data_dir;
  if (cfg->ca_file && *cfg->ca_file) c->http.setCaFile(cfg->ca_file);
#ifndef __linux__   // there the system keeps its own up to date
  else if (fs::exists(c->root + "/core/certs/cacert.pem")) Http::setBundledRoots(c->root + "/core/certs/cacert.pem");
#endif
  Http::globalInit();
  plat_init();
  std::error_code ec; fs::create_directories(c->data + "/players", ec);
  c->net.reset(new Net(c->http.getCaFile()));
  g_core = c;
  return c;
}
void bt_close(bt_core* c) { if (!c) return; if (g_core == c) g_core = nullptr; delete c; }
const char* bt_last_error(bt_core* c) { return c ? t_err.c_str() : "no core"; }

static int resolveWith(bt_core* c, const char* video_id, const char* client, const std::string& known, bt_video** out);
// A player version read ahead is used for 6 hours (YouTube accepts a player's signature timestamp for days); a video
// that fails with it resolves again the usual way, from its page.
int bt_resolve(bt_core* c, const char* video_id, const char* client, bt_video** out) {
  if (!c || !video_id || !out) return 1;
  std::lock_guard<std::recursive_mutex> lock(c->mu);
  const std::string known = plat_now_ms() - c->preparedAt < 6 * 3600 * 1000.0 ? c->preparedPlayer : "";
  int rc = resolveWith(c, video_id, client, known, out);
  if (rc && !known.empty()) {
    c->log("resolving with the prepared player " + known + " failed (" + t_err + "); again from the page");
    c->preparedPlayer.clear(); c->preparedAt = 0;
    rc = resolveWith(c, video_id, client, "", out);
  }
  return rc;
}
int bt_prepare_playback(bt_core* c) {
  if (!c) return 1;
  t_err.clear();
  std::lock_guard<std::recursive_mutex> lock(c->mu);
  Runtime rt; std::string v;
  if (!rt.boot(SESSION_JS)) { t_err = "engine: " + rt.err; return 1; }
  const std::string clientKey = bt_signed_in(c) ? "tv_samsung" : "tv_simply";   // as bt_resolve picks it
  if (!rt.run("bt_player_version(" + jstr(clientKey) + ")", v)) { t_err = rt.err.substr(0, rt.err.find('\n')); return 1; }
  const std::vector<std::string> b = split(v, '\n');
  if (b.size() < 3) { t_err = "unexpected player version answer"; return 1; }
  Players players(c);
  PlayerUse pu; std::string why;
  if (!players.want(b[0], b[1], b[2], pu, why)) { t_err = "player " + b[0] + " not usable: " + why; return 1; }
  c->preparedPlayer = b[0]; c->preparedAt = plat_now_ms();
  c->log("prepared player " + b[0] + " (" + pu.source + ")");
  return 0;
}
static int resolveWith(bt_core* c, const char* video_id, const char* client, const std::string& known, bt_video** out) {
  *out = nullptr; t_err.clear();
  Runtime rt; std::string v;
  if (!rt.boot(SESSION_JS)) { t_err = "engine: " + rt.err; return 1; }
  // Signed in, videos resolve through the full TV client, the only one YouTube accepts the account from: its viewing
  // reports then count in the account's history and resume points.
  const bool signedIn = useAccount(c, rt);
  const std::string clientKey = client && *client ? client : signedIn ? "tv_samsung" : "tv_simply";
  const std::string sessFile = c->data + "/session-" + clientKey + ".json";
  std::string saved; { std::lock_guard<std::mutex> l(c->stateMu); host_read(sessFile, saved); }
  if (!rt.run("bt_boot(" + jstr(clientKey) + "," + jstr(video_id) + "," + jstr(saved) + "," + jstr(known) + ")", v)) { t_err = rt.err; return 1; }
  const std::vector<std::string> b = split(v, '\n');
  if (b.size() < 4) { t_err = "unexpected bootstrap answer"; return 1; }
  const std::string id = b[0], variantPath = b[1], variant = b[2];
  if (id == known) c->log("prepared player " + id + " (" + variant + ")");
  else { c->log("page names player " + id + " (" + variant + ")"); c->preparedPlayer = id; c->preparedAt = plat_now_ms(); }

  // PO token for the session. Mode 0 (default) only reuses a token made earlier because a download was refused;
  // mode 2 makes one now (in its own runtime, before the player is loaded, to keep the peak low).
  std::string potState = "none", pot, visitor; int potBytes = 0;
  if (!rt.run("JSON.parse(bt_state()).visitorData", visitor)) visitor.clear();
  if (c->cfg.pot_mode != 1) {
    if (visitor.empty()) potState = "failed: no visitor data";
    else pot = sessionPot(c, clientKey, visitor, potState, potBytes, c->cfg.pot_mode == 2);
    if (pot.empty() && c->cfg.pot_mode == 2) { t_err = "PO token required but not available (" + potState + ")"; return 1; }
  }

  Players players(c);
  PlayerUse pu; std::string why;
  bool have = players.want(id, variantPath, variant, pu, why);
  if (!have) { c->log("player " + id + "-" + variant + " not usable: " + why); have = players.fallback(variant, id + "-" + variant, pu); }
  if (!have) { t_err = "no usable player version: " + id + "-" + variant + " failed (" + why + ") and the cache holds no earlier good version"; return 1; }

  bool rebuilt = false;
  for (int round = 0; round < 4; round++) {
    c->log("using player " + pu.key + " (" + pu.source + ", sts " + pu.sts + ")");
    std::string fail, challenges;
    bool sessionError = false;
    if (!rt.run("yt_load_plain(" + jstr(pu.slim) + ")", v)) fail = "slim player did not load: " + rt.err;
    else if (!rt.run("bt_player(" + pu.sts + ")", v)) { fail = rt.err; sessionError = true; }
    else if (!rt.run("bt_formats(" + jstr(pot) + ")", v)) { fail = "solve failed: " + rt.err; rt.run("bt_challenges()", challenges); }
    if (fail.empty()) {
      bt_video* vid = new bt_video();
      if (!parseVideo(v, *vid)) { delete vid; t_err = "no formats in the answer"; return 1; }
      vid->fields.push_back({"player_source", pu.source});
      vid->fields.push_back({"player_used", pu.key});
      vid->fields.push_back({"pot", potState});
      vid->fields.push_back({"pot_integrity_bytes", std::to_string(potBytes)});
      std::string st; if (rt.run("bt_state()", st)) { std::lock_guard<std::mutex> l(c->stateMu); host_write(sessFile, st); }
      vid->resolvedAtMs = plat_now_ms();
      vid->clientKey = clientKey; vid->visitor = visitor; vid->pot = pot;
      if (signedIn && clientKey == "tv_samsung") {
        std::string acc; secret_load(accountFile(c), acc);
        const std::string tok = jsonField(acc, "access_token"), type = jsonField(acc, "token_type");
        if (!tok.empty()) vid->auth = (type.empty() ? "Bearer" : type) + " " + tok;
      }
      { static const char* A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";   // client playback nonce
        std::random_device rd; for (int i = 0; i < 16; i++) vid->cpn += A[rd() % 64]; }
      *out = vid;
      return 0;
    }
    if (sessionError) { t_err = fail.substr(0, fail.find('\n')); return 1; }   // not the player's fault (unplayable, HTTP error)
    c->log(pu.key + ": " + fail.substr(0, fail.find('\n')));
    // A slim file that fails is rebuilt once, recording this video's challenges as well; after that the version is
    // demoted and the newest other good version answers.
    if (pu.source != "fallback" && !rebuilt) {
      rebuilt = true;
      PlayerUse nu;
      if (players.build(id, variantPath, pu.key, challenges, nu, why)) { pu = nu; continue; }
      fail = why;
    }
    players.demote(pu.key, fail);
    const std::string bad = pu.key;
    if (!players.fallback(variant, bad, pu)) { t_err = "no usable player version: " + bad + " failed (" + fail.substr(0, 200) + ") and the cache holds no earlier good version"; return 1; }
  }
  t_err = "gave up after repeated player failures";
  return 1;
}

void bt_video_free(bt_video* v) { delete v; }
const char* bt_video_field(const bt_video* v, const char* name) { const std::string* s = v && name ? v->field(name) : nullptr; return s ? s->c_str() : ""; }
int bt_video_format_count(const bt_video* v) { return v ? (int)v->formats.size() : 0; }
const bt_format* bt_video_format(const bt_video* v, int i) { return v && i >= 0 && i < (int)v->formats.size() ? &v->formats[i].f : nullptr; }
int bt_video_caption_count(const bt_video* v) { return v ? (int)v->captions.size() : 0; }
const bt_caption* bt_video_caption(const bt_video* v, int i) { return v && i >= 0 && i < (int)v->captions.size() ? &v->captions[i].c : nullptr; }

int bt_fetch(bt_core* c, const bt_video* v, const bt_format* f, long long offset, long long length, bt_data_cb cb, void* user, long long* got, int* http_status) {
  if (!c || !v || !f || !cb || offset < 0 || length <= 0) return 1;
  t_err.clear();
  if (!*f->url) { t_err = "this format has no address (SABR only)"; return 1; }
  long long n = 0; int status = 0;
  // Two reasons are known for a 403. YouTube gives some videos only up to their first 60 s without a PO token
  // (report/notes-core.md): make one at the first refusal. And a format URL used within a few seconds of the player
  // response was refused (report/notes-player-slicing.md, "the timing finding"): if a token is no help, retry on the
  // same URL for a while.
  bool triedPot = false; int early = 0;
  for (int attempt = 0;; attempt++) {
    HttpRequest rq; rq.url = f->url; rq.timeoutSec = 300;
    { std::lock_guard<std::recursive_mutex> lock(c->mu); if (!v->pot.empty() && rq.url.find("&pot=") == std::string::npos) rq.url += "&pot=" + v->pot; }   // base64url: no escaping needed
    rq.headers = {"user-agent: " + std::string(bt_video_field(v, "user_agent")), "range: bytes=" + std::to_string(offset) + "-" + std::to_string(offset + length - 1),
                  "origin: https://www.youtube.com", "referer: https://www.youtube.com/"};
    bool stop = false;
    rq.sink = [&](const unsigned char* p, size_t len) { n += (long long)len; if (cb(user, p, len)) { stop = true; return false; } return true; };
    rq.stop = [&] { if (cb(user, nullptr, 0)) stop = true; return stop; };   // while nothing arrives: still wanted?
    HttpResponse rs;
    // Test hook: BT_TEST_POT_GATE=1 answers 403 to any request without a token, as YouTube would if it enforced one.
    const bool gate = getenv("BT_TEST_POT_GATE") && rq.url.find("&pot=") == std::string::npos;
    // Each thread has its own connection (reuse within the thread); c->http belongs to the engine jobs.
    static thread_local Http http;
    if (http.getCaFile() != c->http.getCaFile()) http.setCaFile(c->http.getCaFile());
    const bool ok = gate ? (rs.status = 403, true) : http.perform(rq, rs);
    status = rs.status;
    if (stop) break;   // the caller had enough: not an error, and nothing to try again
    if (!ok) { if (n == 0 && attempt < 2) { plat_sleep_ms(500); continue; } t_err = "media request: " + rs.err; break; }
    if (status == 403 && n == 0) {
      const int sinceMs = (int)(plat_now_ms() - v->resolvedAtMs);
      const bool hadPot = rq.url.find("&pot=") != std::string::npos;
      c->log("media request refused (itag " + std::to_string(f->itag) + " at " + std::to_string(offset) + (hadPot ? ", with" : ", without") + " a PO token) " + std::to_string(sinceMs) + " ms after the player response");
      if (!hadPot && !triedPot && c->cfg.pot_mode == 0 && !v->visitor.empty()) {
        triedPot = true;
        std::lock_guard<std::recursive_mutex> lock(c->mu);
        if (!v->pot.empty()) continue;   // another stream made one meanwhile
        // After a failure, not again for a minute: every refused piece of every stream comes through here.
        if (!c->potFailedAt || plat_now_ms() - c->potFailedAt > 60000) {
          std::string st; int bytes = 0;
          const std::string p = sessionPot(c, v->clientKey, v->visitor, st, bytes);
          c->potFailedAt = p.empty() ? plat_now_ms() : 0;
          if (!p.empty()) { const_cast<bt_video*>(v)->pot = p; continue; }
        }
      }
      if (early < 5 && sinceMs < 12000) { early++; plat_sleep_ms(1500); continue; }
    }
    if (status != 200 && status != 206) t_err = "media request: HTTP " + std::to_string(status);
    break;
  }
  if (got) *got = n;
  if (http_status) *http_status = status;
  return t_err.empty() ? 0 : 1;
}

}  // extern "C"

// SABR session over a video's audio track and, if not NULL, its video track; nullptr (t_err says why) if the video
// has no SABR address or the formats are not its own.
static std::unique_ptr<sabr::Session> sabrSession(bt_core* c, const bt_video* v, const bt_format* video, const bt_format* audio) {
  const std::string url = bt_video_field(v, "sabr_url");
  if (url.empty()) { t_err = "no SABR address for this video"; return nullptr; }
  const FormatRec* recs[2] = {nullptr, nullptr};
  for (const FormatRec& r : v->formats) { if (&r.f == audio) recs[0] = &r; if (video && &r.f == video) recs[1] = &r; }
  if (!recs[0] || (video && !recs[1]) || recs[0]->muxed || (recs[1] && recs[1]->muxed)) { t_err = "format not of this video, or muxed"; return nullptr; }
  std::vector<sabr::Format> tracks;
  for (const FormatRec* r : recs) if (r) { sabr::Format f; f.itag = r->f.itag; f.lmt = r->lmt; f.xtags = r->xtags; f.size = r->f.content_length; f.height = r->f.height; tracks.push_back(f); }
  sabr::Client cl;
  const std::vector<std::string> ci = split(bt_video_field(v, "sabr_client"), ',');
  if (ci.size() >= 6) { cl.id = atoi(ci[0].c_str()); cl.version = ci[1]; cl.osName = ci[2]; cl.osVersion = ci[3]; cl.deviceMake = ci[4]; cl.deviceModel = ci[5]; }
  cl.userAgent = bt_video_field(v, "user_agent");
  std::string pot; { std::lock_guard<std::recursive_mutex> lock(c->mu); pot = sabr::base64Decode(v->pot); }
  // Test hook: BT_TEST_SABR_BAD_POT starts the session with a token the server cannot take (plan-sabr.md, step 5).
  if (getenv("BT_TEST_SABR_BAD_POT")) { if (pot.empty()) pot.assign(80, 'x'); for (size_t i = 8; i < pot.size(); i += 3) pot[i] ^= 0x5a; }
  return std::unique_ptr<sabr::Session>(new sabr::Session(url, sabr::base64Decode(bt_video_field(v, "sabr_config")), cl, pot, tracks, c->http.getCaFile()));
}

// The PO token of a SABR session (plan-sabr.md, step 5), after every answer. StreamProtectionStatus 2 (pending: the
// server still sends, for a while) or 3 (required: it stops) asks for one. Without a token: the session's (saved, or
// minted). With one the server has seen already: a new one, minted afresh (a token graded badly, or expired in a
// long session); twice at most until the server says OK again. Returns false when the server stops sending and
// there is nothing left to try.
struct SabrPot {
  bool sent = false;   // a token goes with the requests
  int seen = 0;        // answers to requests that carried it
  int renewals = 0, last = 0;
  bool after(bt_core* c, const bt_video* v, const sabr::Answer& a, sabr::Session& s) {
    if (sent) seen++;
    if (a.protection && a.protection != last) {
      c->log(std::string("SABR: attestation ") + (a.protection == 1 ? "OK" : a.protection == 2 ? "pending" : a.protection == 3 ? "required" : "status " + std::to_string(a.protection)));
      last = a.protection;
    }
    if (a.protection == 1) { renewals = 0; return true; }
    if (a.protection != 2 && a.protection != 3) return true;
    if (c->cfg.pot_mode == 1 || v->visitor.empty()) return a.protection != 3;
    if (sent && seen < 1) return true;            // the token goes with the next request
    if (sent && renewals >= 2) return a.protection != 3;
    const bool fresh = sent;                       // the server has seen this one and does not take it
    std::string p, st; int bytes = 0;
    { std::lock_guard<std::recursive_mutex> lock(c->mu); p = sessionPot(c, v->clientKey, v->visitor, st, bytes, true, fresh); if (!p.empty()) const_cast<bt_video*>(v)->pot = p; }
    if (p.empty()) return a.protection != 3;
    if (fresh) renewals++;
    c->log(std::string("SABR: sending ") + (fresh ? "a new PO token" : "the session's PO token") + " (" + st + ")");
    s.setPoToken(sabr::base64Decode(p)); sent = true; seen = 0;
    return true;
  }
};

extern "C" {

// SABR (report/plan-sabr.md): both tracks over the streaming protocol, every byte to cb with its offset in its file.
int bt_sabr_fetch(bt_core* c, const bt_video* v, const bt_format* video, const bt_format* audio, long long start_ms, int max_requests, bt_sabr_cb cb, void* user) {
  if (!c || !v || !audio || !cb) return 1;
  t_err.clear();
  std::unique_ptr<sabr::Session> sp = sabrSession(c, v, video, audio);
  if (!sp) return 1;
  sabr::Session& s = *sp;
  c->log("SABR: fetching itag " + std::to_string(audio->itag) + (video ? " and " + std::to_string(video->itag) : std::string()) + " from " + std::to_string(start_ms) + " ms");

  struct Out : sabr::Sink {
    const bt_format* f[2]; bt_sabr_cb cb; void* user;
    bool data(const sabr::Segment& sg, long long at, const unsigned char* p, size_t n) override { return cb(user, f[sg.track], at, p, n) == 0; }
  } out;
  out.f[0] = audio; out.f[1] = video; out.cb = cb; out.user = user;
  long long t = start_ms;
  int idle = 0;
  SabrPot pot; pot.sent = s.hasPoToken();
  for (int i = 0; i < max_requests; i++) {
    const sabr::Answer a = s.request(t, out);
    if (a.stopped) return 0;
    if (!a.error.empty()) { t_err = a.error; return 1; }
    if (a.foreignBytes) c->log("SABR: skipped " + std::to_string(a.foreignBytes) + " bytes of formats not asked for");
    if (a.redirected) continue;
    if (s.finished()) return 0;
    const bool goOn = pot.after(c, v, a, s);
    const long long next = s.bufferedEndMs();
    if (!a.mediaBytes && next <= t) {
      if (!goOn) { t_err = "SABR: the server wants a PO token it accepts (attestation required)"; return 1; }
      if (++idle >= 3) { t_err = "SABR: the server sends nothing more"; return 1; }
    } else idle = 0;
    if (next > t) t = next;
    if (a.backoffMs > 0) plat_sleep_ms((int)(a.backoffMs < 30000 ? a.backoffMs : 30000));
  }
  t_err = "SABR: request limit reached";
  return 1;
}

}  // extern "C"

// ---------------------------------------------------------------- read-ahead stream
// A GET for the live stream (playlists, segments) with the client's User-Agent; stop aborts a transfer in progress.
static bool liveGet(bt_core* c, const std::string& url, const std::string& ua, std::string& body, int& status, std::string& err, const std::atomic<bool>& stop) {
  HttpRequest rq; rq.url = url; rq.timeoutSec = 30; rq.headers = {"user-agent: " + ua};
  body.clear(); err.clear(); status = 0;
  rq.sink = [&](const unsigned char* p, size_t n) { if (stop) return false; body.append((const char*)p, n); return true; };
  rq.stop = [&] { return stop.load(); };
  static thread_local Http http;
  if (http.getCaFile() != c->http.getCaFile()) http.setCaFile(c->http.getCaFile());
  HttpResponse rs;
  const bool ok = http.perform(rq, rs);
  status = rs.status;
  if (!ok) err = rs.err;
  return ok;
}

// Test hook: BT_TEST_RATE_FILE names a file holding a speed in kbit/s (0 or missing: no limit), read again every
// second; media downloads of all streams together are held to it. For trying the player's adaptive quality.
static long long testRateKbps() {
  static const char* path = getenv("BT_TEST_RATE_FILE");
  if (!path) return 0;
  static std::mutex m; static double readAt = -1e9; static long long kbps = 0;
  std::lock_guard<std::mutex> lk(m);
  if (plat_now_ms() - readAt > 1000) {
    readAt = plat_now_ms(); kbps = 0;
    if (FILE* fp = fopen(path, "rb")) { char b[32] = {0}; if (fread(b, 1, sizeof b - 1, fp) > 0) kbps = atoll(b); fclose(fp); }
  }
  return kbps;
}
static void testThrottle(size_t n) {   // sleeps so that the bytes taken so far keep to the limit
  const long long kbps = testRateKbps();
  if (kbps <= 0) return;
  static std::mutex m; static double budgetAt = 0;
  double wait;
  { std::lock_guard<std::mutex> lk(m);
    const double now = plat_now_ms();
    if (budgetAt < now) budgetAt = now;
    budgetAt += n * 8.0 / kbps;   // ms
    wait = budgetAt - now; }
  if (wait > 1) plat_sleep_ms((int)wait);
}

struct SabrFeed;
struct bt_stream {
  bt_core* c; const bt_video* v; const bt_format* f;
  std::shared_ptr<SabrFeed> feed; int track = -1;   // SABR (bt_sabr_stream_open): the feed and which of its tracks
  // Live (bt_live_open): segments in order, oldest first; read drains the front. ended = the broadcast stopped.
  bool live = false, ended = false;
  std::string hls, ua; int maxHeight = 1080;
  std::deque<std::string> q; size_t qOff = 0;
  void sleepOpen(int ms) { std::unique_lock<std::mutex> lk(m); cv.wait_for(lk, std::chrono::milliseconds(ms), [this] { return closing.load(); }); }
  void fail(const std::string& e) { std::lock_guard<std::mutex> lk(m); fatal = e; cv.notify_all(); }
  // The master playlist gives one variant per height (MPEG-TS, video and audio together). Its own playlist is read once:
  // it lists hours of segments (4 MB), and segment addresses differ only in their number (/sq/N/), so the worker counts on
  // from the newest one. A segment not made yet is held by the server for a few seconds, then answered 404.
  void runLive() {
    std::string body, err; int status = 0;
    if (!liveGet(c, hls, ua, body, status, err, closing) || status != 200) return fail("live: master playlist: " + (err.empty() ? "HTTP " + std::to_string(status) : err));
    std::vector<std::string> lines = split(body, '\n');
    std::string url, low; int h = 0, lowH = 1 << 30;
    for (size_t i = 0; i < lines.size(); i++) {
      if (lines[i].compare(0, 18, "#EXT-X-STREAM-INF:") != 0) continue;
      const size_t r = lines[i].find("RESOLUTION="), x = r == std::string::npos ? r : lines[i].find('x', r);
      const int hh = x == std::string::npos ? 0 : atoi(lines[i].c_str() + x + 1);
      size_t k = i + 1; while (k < lines.size() && (lines[k].empty() || lines[k][0] == '#')) k++;
      if (k >= lines.size()) break;
      std::string u = lines[k]; while (!u.empty() && (u.back() == '\r' || u.back() == ' ')) u.pop_back();
      if (hh <= maxHeight && hh > h) { h = hh; url = u; }
      if (hh < lowH) { lowH = hh; low = u; }
    }
    if (url.empty()) { url = low; h = lowH; }
    if (url.empty()) return fail("live: no variant in the master playlist");
    if (!liveGet(c, url, ua, body, status, err, closing) || status != 200) return fail("live: playlist: " + (err.empty() ? "HTTP " + std::to_string(status) : err));
    std::string newest;
    for (size_t e = body.size(); e > 0 && newest.empty();) {
      size_t b = body.rfind('\n', e - 1); b = b == std::string::npos ? 0 : b + 1;
      std::string l = body.substr(b, e - b); while (!l.empty() && (l.back() == '\r' || l.back() == '\n' || l.back() == ' ')) l.pop_back();
      if (!l.empty() && l[0] != '#') newest = l;
      e = b ? b - 1 : 0;
    }
    body.clear(); body.shrink_to_fit();
    const size_t a = newest.find("/sq/");
    if (a == std::string::npos) return fail("live: no segment number in the playlist");
    size_t d = a + 4; while (d < newest.size() && isdigit((unsigned char)newest[d])) d++;
    long long sq = atoll(newest.c_str() + a + 4) - 2;   // three segments behind the newest: a little margin, as players keep
    if (sq < 0) sq = 0;
    const std::string head = newest.substr(0, a + 4);
    std::string tail = newest.substr(d);
    const size_t du = tail.find("/dur/");   // each segment's own length; optional
    if (du != std::string::npos) { size_t z = tail.find('/', du + 5); tail.erase(du, (z == std::string::npos ? tail.size() : z) - du); }
    { std::lock_guard<std::mutex> lk(m); liveHeight = h; }
    int misses = 0, failures = 0;
    while (!closing) {
      { std::unique_lock<std::mutex> lk(m); cv.wait(lk, [this] { return closing || q.size() < 3; }); }
      if (closing) break;
      std::string seg;
      const bool ok = liveGet(c, head + std::to_string(sq) + tail, ua, seg, status, err, closing);
      if (closing) break;
      if (ok && status == 200 && !seg.empty()) {
        std::lock_guard<std::mutex> lk(m); q.push_back(std::move(seg)); sq++; misses = failures = 0; cv.notify_all();
      } else if (status == 404 || status == 204 || (ok && status == 200)) {
        if (++misses >= 8) { std::lock_guard<std::mutex> lk(m); ended = true; cv.notify_all(); break; }   // about a minute without a new segment
        sleepOpen(1000);
      } else {
        if (++failures >= 5) return fail("live: segment " + std::to_string(sq) + ": " + (err.empty() ? "HTTP " + std::to_string(status) : err));
        sleepOpen(500 * failures);
      }
    }
  }
  int liveHeight = 0;
  long long size = 0, ahead = 8 << 20;
  static const long long CHUNK = 1 << 20;
  std::mutex m; std::condition_variable cv;
  std::map<long long, std::string> chunks;   // chunk index -> complete bytes
  // The chunk being downloaded: readers take its bytes as they arrive (a header, or the place just seeked to, is
  // ready before the whole megabyte is: on a slow network that is seconds).
  long long curIdx = -1; std::string cur;
  std::atomic<long long> pos{0};
  std::atomic<long long> netBytes{0}, netMs{0};   // bt_stream_stats
  std::atomic<bool> cancelled{false}, closing{false};
  std::string fatal;                          // set when a chunk keeps failing
  std::thread worker;

  long long first() const { return pos.load() / CHUNK; }
  long long last() const { long long e = pos.load() + ahead; if (e > size) e = size; return e <= 0 ? 0 : (e - 1) / CHUNK; }
  bool wanted(long long i) const { return i >= first() && i <= last(); }
  void run() {
    std::unique_lock<std::mutex> lk(m);
    int failures = 0;
    while (!closing) {
      for (auto it = chunks.begin(); it != chunks.end();) { if (it->first < first() - 1 || it->first > last() + 1) it = chunks.erase(it); else ++it; }
      long long idx = -1;
      for (long long i = first(); i <= last() && pos.load() < size; i++) if (!chunks.count(i)) { idx = i; break; }
      if (idx < 0 || !fatal.empty()) { cv.wait(lk); continue; }
      const long long off = idx * CHUNK, len = off + CHUNK > size ? size - off : CHUNK;
      curIdx = idx; cur.clear(); cur.reserve((size_t)len);
      lk.unlock();
      // Speed counted as bytes arrive (a megabyte takes seconds on a slow network): bytes, and the time since the request.
      struct Sink { bt_stream* s; long long idx; double t0; long long ms0; } sk{this, idx, plat_now_ms(), netMs.load()};
      auto cb = [](void* u, const unsigned char* p, size_t n) -> int {
        Sink* k = (Sink*)u;
        if (k->s->closing || !k->s->wanted(k->idx)) return 1;   // seeked away: stop this download
        { std::lock_guard<std::mutex> g(k->s->m); k->s->cur.append((const char*)p, n); k->s->cv.notify_all(); }
        testThrottle(n);
        k->s->netBytes += (long long)n;
        k->s->netMs = k->ms0 + (long long)(plat_now_ms() - k->t0);
        return 0;
      };
      long long got = 0; int status = 0;
      const int rc = bt_fetch(c, v, f, off, len, cb, &sk, &got, &status);
      netMs = sk.ms0 + (long long)(plat_now_ms() - sk.t0);
      const std::string err = rc ? std::string(bt_last_error(c)) : std::string();
      lk.lock();
      std::string buf = std::move(cur);
      cur.clear(); curIdx = -1;
      if ((long long)buf.size() == len) { chunks[idx] = std::move(buf); failures = 0; }
      else if (!closing && wanted(idx)) {
        c->log("media chunk " + std::to_string(idx) + " of itag " + std::to_string(f->itag) + ": " + std::to_string(buf.size()) + " of " + std::to_string(len) + " bytes, HTTP " + std::to_string(status) + (err.empty() ? "" : ", " + err) + "; try " + std::to_string(failures + 1));
        if (++failures >= 4) fatal = err.empty() ? "media request: short read" : err;
        else { lk.unlock(); plat_sleep_ms(500.0 * failures); lk.lock(); }
      }
      cv.notify_all();
    }
  }
};

// ---------------------------------------------------------------- SABR read-ahead (report/plan-sabr.md, step 2)
// One SABR session feeds the two streams of a playback (the audio and the video track). Each track keeps the segments
// around its reader's position, as they arrive, keyed by their offset in the file; what lies behind is dropped. A read
// where nothing is held becomes a request at the time of that byte, from the track's index (sidx or Cues, in the init
// segment). Requests go on while a track has less than its read-ahead; one answer is about 10 s of both tracks.
struct SabrFeed {
  bt_core* c = nullptr; const bt_video* v = nullptr;
  const bt_format* f[2] = {nullptr, nullptr};   // the session's tracks: 0 audio, 1 video (or none)
  std::unique_ptr<sabr::Session> s;
  std::mutex m; std::condition_variable cv;
  struct Track {
    bool open = false;
    long long size = 0, pos = 0, ahead = 4 << 20, limit = 0;   // limit: farther ahead than this is not kept
    std::map<long long, std::string> have;   // offset in the file -> a segment's bytes (growing while it arrives)
    std::vector<sabr::Cue> index;
    std::atomic<long long> netBytes{0};
  } t[2];
  int tracks = 1;
  bool closing = false, abort = false;
  long long reqMs = -1;   // the time of the request in flight
  std::string fatal;
  std::atomic<long long> netMs{0};
  std::thread worker;
  static const long long kBehind = 1 << 20;   // kept behind the reader: players step back a little now and then

  long long timeOf(int k, long long byte) const {   // the start of the segment holding byte (0 before the index)
    const std::vector<sabr::Cue>& ix = t[k].index;
    long long ms = 0;
    for (size_t lo = 0, hi = ix.size(); lo < hi;) { size_t mid = (lo + hi) / 2; if (ix[mid].offset <= byte) { ms = ix[mid].ms; lo = mid + 1; } else hi = mid; }
    return ms;
  }
  long long heldEnd(int k) const {   // the end of the bytes held from the reader's position on, without a gap
    const Track& T = t[k];
    long long e = T.pos;
    auto it = T.have.upper_bound(e);
    if (it != T.have.begin()) --it;
    for (; it != T.have.end() && it->first <= e; ++it) e = (std::max)(e, it->first + (long long)it->second.size());
    return e;
  }
  void prune(int k) {
    Track& T = t[k];
    for (auto it = T.have.begin(); it != T.have.end();) {
      const long long end = it->first + (long long)it->second.size();
      if (end < T.pos - kBehind || it->first > T.pos + T.limit) it = T.have.erase(it); else ++it;
    }
  }

  struct Sink : sabr::Sink {
    SabrFeed* F;
    bool begin(const sabr::Segment& sg) override {
      std::lock_guard<std::mutex> lk(F->m);
      const Track& T = F->t[sg.track];
      return T.open && sg.offset + sg.length >= T.pos - kBehind && sg.offset <= T.pos + T.limit;   // else not wanted: skipped
    }
    bool stop() override { std::lock_guard<std::mutex> lk(F->m); return F->closing || F->abort; }
    bool data(const sabr::Segment& sg, long long at, const unsigned char* p, size_t n) override {
      std::lock_guard<std::mutex> lk(F->m);
      if (F->closing || F->abort) return false;
      Track& T = F->t[sg.track];
      T.netBytes += (long long)n;
      std::string& b = T.have[sg.offset];   // a segment comes again after a seek: only bytes not held yet are added
      const long long in = at - sg.offset, held = (long long)b.size();
      if (in + (long long)n <= held) return true;
      if (in > held) return true;   // a gap (should not happen): this piece stops here
      if (b.empty() && sg.length > 0) b.reserve((size_t)sg.length);
      b.append((const char*)p + (held - in), (size_t)(in + (long long)n - held));
      F->cv.notify_all();
      return true;
    }
    void end(const sabr::Segment& sg, bool complete) override {
      if (!sg.init || !complete) return;
      std::lock_guard<std::mutex> lk(F->m);
      Track& T = F->t[sg.track];
      auto it = T.have.find(sg.offset);
      if (!T.index.empty() || it == T.have.end()) return;
      if (!sabr::readIndex((const unsigned char*)it->second.data(), it->second.size(), T.index)) F->fatal = "SABR: no index in the init segment of itag " + std::to_string(F->f[sg.track]->itag);
      F->cv.notify_all();
    }
  };

  void run() {
    Sink sink; sink.F = this;
    std::unique_lock<std::mutex> lk(m);
    int failures = 0, idle = 0, stuck = 0;
    SabrPot pot; pot.sent = s->hasPoToken();
    long long lastHeld[2] = {-1, -1}, lastPos[2] = {-1, -1};
    while (!closing) {
      // The time to ask for: the earliest byte a reader will want and the track does not have, unless all have enough.
      long long want = -1; bool jump = false, init = false;
      for (int k = 0; k < tracks; k++) {
        const Track& T = t[k];
        if (!T.open) continue;
        const long long e = heldEnd(k);
        if (e >= T.size || e - T.pos >= T.ahead) continue;
        if (T.index.empty() && !T.have.empty() && T.have.begin()->first == 0) continue;   // the init segment is arriving
        const long long ms = timeOf(k, e);
        // The init segment again: wanted, or never kept (it came before this track's reader opened; the server counts
        // it as sent).
        if (T.index.empty() || e < T.index[0].offset) init = jump = true;
        long long end = 0;   // asked for just where the session's run of this track ends: go on; else a jump
        if (!s->rangeEnd(k, end) || ms < end - 1000 || ms > end + 1000) jump = true;
        if (want < 0 || ms < want) want = ms;
      }
      if (want < 0 || !fatal.empty()) { cv.wait(lk); continue; }
      bool fresh = true;
      for (int k = 0; k < tracks; k++) { long long e; if (s->rangeEnd(k, e)) fresh = false; }
      if (jump && !fresh) s->seek(init);
      // Answers that do not move any reader's track on (the bytes it waits for never come): an error, not a loop.
      bool moved = false;
      for (int k = 0; k < tracks; k++) { const long long h = heldEnd(k); if (h != lastHeld[k] || t[k].pos != lastPos[k]) moved = true; lastHeld[k] = h; lastPos[k] = t[k].pos; }
      if (moved) stuck = 0;
      else if (++stuck >= 4) { fatal = "SABR: the answers do not bring the bytes the player waits for (at " + std::to_string(want) + " ms)"; cv.notify_all(); continue; }
      if (jump && !fresh) c->log("SABR: jump to " + std::to_string(want) + " ms" + (init ? ", init segments again" : ""));
      reqMs = want; abort = false;
      lk.unlock();
      const double t0 = plat_now_ms();
      const sabr::Answer a = s->request(want, sink);
      netMs += (long long)(plat_now_ms() - t0);
      const bool goOn = pot.after(c, v, a, *s);
      lk.lock();
      reqMs = -1;
      if (closing) break;
      if (a.stopped) continue;   // a seek elsewhere: ask again from there
      if (!a.error.empty()) {
        c->log("SABR request at " + std::to_string(want) + " ms: " + a.error + "; try " + std::to_string(failures + 1));
        if (a.reload || ++failures >= 4) { fatal = a.error; cv.notify_all(); continue; }
        cv.wait_for(lk, std::chrono::milliseconds(500 * failures), [this] { return closing; });
        continue;
      }
      failures = 0;
      if (a.foreignBytes) c->log("SABR: skipped " + std::to_string(a.foreignBytes) + " bytes of formats not asked for");
      if (!a.mediaBytes && !a.redirected) {
        if (!goOn) { fatal = "SABR: the server wants a PO token it accepts (attestation required)"; cv.notify_all(); continue; }
        if (++idle >= 5) { fatal = "SABR: the server sends nothing more at " + std::to_string(want) + " ms"; cv.notify_all(); continue; }
      } else idle = 0;
      const long long wait = a.backoffMs > 0 ? (std::min<long long>)(a.backoffMs, 30000) : idle ? 300LL * idle : 0;
      if (wait) cv.wait_for(lk, std::chrono::milliseconds(wait), [this] { return closing; });
    }
  }
};

static std::mutex g_feedsMu;
static std::vector<std::weak_ptr<SabrFeed>> g_feeds;   // open feeds, for the second stream of a playback to join

extern "C" {

bt_stream* bt_sabr_stream_open(bt_core* c, const bt_video* v, const bt_format* video, const bt_format* audio, int want_audio, long long readahead) {
  if (!c || !v || !audio || (!want_audio && !video)) return nullptr;
  t_err.clear();
  const int k = want_audio ? 0 : 1;
  std::shared_ptr<SabrFeed> F;
  {
    std::lock_guard<std::mutex> g(g_feedsMu);
    for (size_t i = 0; i < g_feeds.size();) {
      std::shared_ptr<SabrFeed> x = g_feeds[i].lock();
      if (!x) { g_feeds.erase(g_feeds.begin() + (long)i); continue; }
      if (!F && x->c == c && x->v == v && x->f[0] == audio && x->f[1] == video) {
        std::lock_guard<std::mutex> lk(x->m);
        if (!x->t[k].open && !x->closing) { x->t[k].open = true; F = x; }
      }
      i++;
    }
  }
  if (!F) {
    std::unique_ptr<sabr::Session> s = sabrSession(c, v, video, audio);
    if (!s) return nullptr;
    F = std::make_shared<SabrFeed>();
    F->c = c; F->v = v; F->f[0] = audio; F->f[1] = video; F->tracks = video ? 2 : 1; F->s = std::move(s);
    // The read-ahead is a span of time, the same for both tracks: an answer carries both, so a track asking far
    // ahead (4 MB of audio is minutes) would bring video bytes the video track does not keep. The span is what the
    // read-ahead in bytes gives the heavier track, at least 10 s (one answer).
    const double secs = atof(bt_video_field(v, "length_seconds"));
    const long long bytes = readahead > 0 ? (std::max<long long>)(readahead, 1 << 20) : 4 << 20;
    long long perSec[2] = {1, 1}, aheadSec = 0;
    for (int i = 0; i < F->tracks; i++) {
      F->t[i].size = F->f[i]->content_length;
      perSec[i] = (std::max<long long>)(1, secs > 0 ? (long long)(F->t[i].size / secs) : F->t[i].size / 600);
      const long long s = bytes / perSec[i];
      if (i == 0 || s < aheadSec) aheadSec = s;
    }
    if (aheadSec < 10) aheadSec = 10;
    for (int i = 0; i < F->tracks; i++) {
      SabrFeed::Track& T = F->t[i];
      T.ahead = (std::max<long long>)(aheadSec * perSec[i], 64 << 10);
      T.limit = T.ahead + (std::max<long long>)(30 * perSec[i], 1 << 20);   // one answer is ~10 s; keep 30 s of slack
    }
    c->log("SABR: read-ahead " + std::to_string(aheadSec) + " s (" + std::to_string(F->t[0].ahead >> 10) + " KB audio" + (F->tracks > 1 ? ", " + std::to_string(F->t[1].ahead >> 10) + " KB video" : std::string()) + ")");
    F->t[k].open = true;
    SabrFeed* raw = F.get();
    F->worker = std::thread([raw] { raw->run(); });
    std::lock_guard<std::mutex> g(g_feedsMu);
    g_feeds.push_back(F);
  }
  bt_stream* st = new bt_stream();
  st->c = c; st->v = v; st->f = F->f[k]; st->size = F->t[k].size; st->feed = F; st->track = k;
  return st;
}

void bt_force_sabr(bt_core* c, int on) { if (c) c->forceSabr = on ? 1 : 0; }
int bt_sabr_forced(bt_core* c) { return c ? c->forceSabr.load() : 0; }

int bt_use_sabr(const bt_video* v, const bt_format* video, const bt_format* audio, int force) {
  if (!v || (!video && !audio) || !*bt_video_field(v, "sabr_url")) return 0;
  for (const FormatRec& r : v->formats) if (r.muxed && (&r.f == video || &r.f == audio)) return 0;
  return force || (video && !*video->url) || (audio && !*audio->url) ? 1 : 0;
}

}  // extern "C"

static long long sabrRead(bt_stream* st, void* buf, long long n) {
  SabrFeed& F = *st->feed; SabrFeed::Track& T = F.t[st->track];
  std::unique_lock<std::mutex> lk(F.m);
  for (;;) {
    if (st->cancelled || F.closing) { t_err = "cancelled"; return -1; }
    if (T.pos >= T.size || n == 0) return 0;
    auto it = T.have.upper_bound(T.pos);
    if (it != T.have.begin()) {
      --it;
      const long long in = T.pos - it->first, avail = (long long)it->second.size() - in;
      if (avail > 0) {
        const long long k = n < avail ? n : avail;
        memcpy(buf, it->second.data() + in, (size_t)k);
        T.pos += k;
        if (in + k == (long long)it->second.size()) F.prune(st->track);
        F.cv.notify_all();
        return k;
      }
    }
    if (!F.fatal.empty()) { t_err = F.fatal; return -1; }
    F.cv.notify_all();
    F.cv.wait(lk);
  }
}
static long long sabrSeek(bt_stream* st, long long p) {
  SabrFeed& F = *st->feed; SabrFeed::Track& T = F.t[st->track];
  std::lock_guard<std::mutex> lk(F.m);
  T.pos = p;
  F.prune(st->track);
  // The answer in flight is of no use if the new place is far from its time: stop it and ask again from there.
  if (F.reqMs >= 0 && F.heldEnd(st->track) == p && !T.index.empty()) {
    const long long ms = F.timeOf(st->track, p);
    if (ms < F.reqMs - 1000 || ms > F.reqMs + 20000) F.abort = true;
  }
  F.cv.notify_all();
  return p;
}
static void sabrClose(bt_stream* st) {
  std::shared_ptr<SabrFeed> F = std::move(st->feed);
  bool last;
  { std::lock_guard<std::mutex> lk(F->m); F->t[st->track].open = false; F->t[st->track].have.clear(); last = !F->t[0].open && !F->t[1].open; if (last) F->closing = true; F->cv.notify_all(); }
  if (last && F->worker.joinable()) F->worker.join();
}

extern "C" {

bt_stream* bt_stream_open(bt_core* c, const bt_video* v, const bt_format* f, long long readahead) {
  if (!c || !v || !f) return nullptr;
  if (f->content_length <= 0) { t_err = "format size unknown"; return nullptr; }
  bt_stream* s = new bt_stream();
  s->c = c; s->v = v; s->f = f; s->size = f->content_length;
  if (readahead > 0) s->ahead = readahead < bt_stream::CHUNK ? bt_stream::CHUNK : readahead;
  s->worker = std::thread([s] { s->run(); });
  return s;
}
long long bt_stream_read(bt_stream* s, void* buf, long long n) {
  if (!s || n < 0) return -1;
  if (s->feed) return sabrRead(s, buf, n);
  std::unique_lock<std::mutex> lk(s->m);
  while (s->live) {
    if (s->cancelled || s->closing) { t_err = "cancelled"; return -1; }
    if (!s->q.empty()) {
      const std::string& f = s->q.front();
      const long long avail = (long long)(f.size() - s->qOff), k = n < avail ? n : avail;
      memcpy(buf, f.data() + s->qOff, (size_t)k);
      s->qOff += (size_t)k; s->pos += k;
      if (s->qOff >= f.size()) { s->q.pop_front(); s->qOff = 0; s->cv.notify_all(); }
      return k;
    }
    if (s->ended) return 0;
    if (!s->fatal.empty()) { t_err = s->fatal; return -1; }
    s->cv.wait(lk);
  }
  for (;;) {
    if (s->cancelled || s->closing) { t_err = "cancelled"; return -1; }
    const long long p = s->pos.load();
    if (p >= s->size || n == 0) return 0;
    auto it = s->chunks.find(p / bt_stream::CHUNK);
    const std::string* have = it != s->chunks.end() ? &it->second : s->curIdx == p / bt_stream::CHUNK ? &s->cur : nullptr;
    const long long in = p - (p / bt_stream::CHUNK) * bt_stream::CHUNK;
    if (have && (long long)have->size() > in) {
      const long long avail = (long long)have->size() - in, k = n < avail ? n : avail;
      memcpy(buf, have->data() + in, (size_t)k);
      s->pos = p + k;
      s->cv.notify_all();
      return k;
    }
    if (!s->fatal.empty()) { t_err = s->fatal; return -1; }
    s->cv.notify_all();
    s->cv.wait(lk);
  }
}
long long bt_stream_seek(bt_stream* s, long long p) {
  if (!s || s->live || p < 0 || p > s->size) return -1;
  if (s->feed) return sabrSeek(s, p);
  std::lock_guard<std::mutex> lk(s->m);
  s->pos = p; s->fatal.clear();
  s->cv.notify_all();
  return p;
}
long long bt_stream_size(bt_stream* s) { return s && !s->live ? s->size : -1; }
int bt_stream_stats(bt_stream* s, long long* bytes, long long* busy_ms) {
  if (!s) return -1;
  if (s->feed) { if (bytes) *bytes = s->feed->t[s->track].netBytes.load(); if (busy_ms) *busy_ms = s->feed->netMs.load(); return 0; }
  if (bytes) *bytes = s->netBytes.load();
  if (busy_ms) *busy_ms = s->netMs.load();
  return 0;
}
bt_stream* bt_live_open(bt_core* c, const bt_video* v, int max_height) {
  if (!c || !v) return nullptr;
  const std::string* h = v->field("hls");
  if (!h || h->empty()) { t_err = "not a live stream (no HLS manifest)"; return nullptr; }
  bt_stream* s = new bt_stream();
  s->c = c; s->v = v; s->f = nullptr; s->live = true; s->hls = *h; s->ua = bt_video_field(v, "user_agent");
  s->maxHeight = max_height > 0 ? max_height : 1080;
  s->worker = std::thread([s] { s->runLive(); });
  return s;
}
int bt_live_height(bt_stream* s) { if (!s) return 0; std::lock_guard<std::mutex> lk(s->m); return s->liveHeight; }
void bt_stream_cancel(bt_stream* s) {
  if (!s) return;
  if (s->feed) { std::lock_guard<std::mutex> lk(s->feed->m); s->cancelled = true; s->feed->cv.notify_all(); return; }
  std::lock_guard<std::mutex> lk(s->m); s->cancelled = true; s->cv.notify_all();
}
void bt_stream_close(bt_stream* s) {
  if (!s) return;
  if (s->feed) { sabrClose(s); delete s; return; }
  { std::lock_guard<std::mutex> lk(s->m); s->closing = true; s->cv.notify_all(); }
  if (s->worker.joinable()) s->worker.join();
  delete s;
}

}  // extern "C"

// ---------------------------------------------------------------- video lists, watch page, pictures
struct ItemRec { std::string id, title, channel, duration, views, published, thumbnail, channelId, avatar, snippet, playlistId; int shelf = -1, type = 0, index = -1; bt_item it{}; };
struct CommentRec { std::string id, author, channelId, avatar, published, likes, replies, repliesToken, text; int flags = 0, level = 0; bt_comment c{}; };
struct ChipRec { std::string title, token; int selected = 0; };
struct ShelfRec { std::string title, kind; };
struct bt_list { std::vector<ItemRec> items; std::vector<ChipRec> chips; std::vector<ShelfRec> shelves; std::vector<CommentRec> comments;
                 std::vector<std::pair<std::string, std::string>> fields; std::string message, more; };
struct TabRec { std::string title, params; int selected = 0; };
struct bt_page { std::vector<std::pair<std::string, std::string>> fields; std::vector<TabRec> tabs; bt_list related, playlist; };

static std::string unescape(const std::string& s) {   // \n and \\ escapes (descriptions, comments)
  std::string v;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '\\' && i + 1 < s.size()) { char n = s[++i]; v += n == 'n' ? '\n' : n; }
    else v += s[i];
  }
  return v;
}
static ItemRec itemOf(const std::vector<std::string>& p, int shelf) {
  ItemRec r; r.id = p[1]; r.title = p[2]; r.channel = p[3]; r.channelId = p[4]; r.avatar = p[5]; r.duration = p[7];
  r.views = p[8]; r.published = p[9]; r.thumbnail = p[10]; r.snippet = p[12];
  r.it.length_seconds = atoi(p[6].c_str()); r.it.live = atoi(p[11].c_str()); r.shelf = shelf;
  if (p.size() >= 16) { r.type = atoi(p[13].c_str()); r.playlistId = p[14]; r.index = atoi(p[15].c_str()); }
  if (p.size() >= 17) r.it.members = atoi(p[16].c_str());
  return r;
}
static void finishItems(bt_list& l) {
  for (ItemRec& r : l.items) {
    r.it.shelf = r.shelf; r.it.type = r.type; r.it.index = r.index; r.it.playlist_id = r.playlistId.c_str();
    r.it.id = r.id.c_str(); r.it.title = r.title.c_str(); r.it.channel = r.channel.c_str(); r.it.duration = r.duration.c_str();
    r.it.views = r.views.c_str(); r.it.published = r.published.c_str(); r.it.thumbnail = r.thumbnail.c_str();
    r.it.channel_id = r.channelId.c_str(); r.it.channel_avatar = r.avatar.c_str(); r.it.snippet = r.snippet.c_str();
  }
}

// Lines of core/js/web.js into a list and, for a page, its fields, tabs and playlist panel.
static void parseLines(const std::string& text, bt_list& l, bt_page* page) {
  int shelf = -1;
  for (const std::string& line : split(text, '\n')) {
    std::vector<std::string> p = split(line, '\t');
    if (p.size() >= 13 && p[0] == "i") l.items.push_back(itemOf(p, shelf));
    else if (p.size() >= 13 && p[0] == "q" && page) page->playlist.items.push_back(itemOf(p, -1));
    else if (p.size() >= 12 && p[0] == "k") {
      CommentRec r; r.id = p[1]; r.author = p[2]; r.channelId = p[3]; r.avatar = p[4]; r.published = p[5]; r.likes = p[6];
      r.replies = p[7]; r.repliesToken = p[8]; r.flags = atoi(p[9].c_str()); r.level = atoi(p[10].c_str()); r.text = unescape(p[11]);
      l.comments.push_back(std::move(r));
    } else if (p.size() >= 2 && p[0] == "c") l.more = p[1];
    else if (p.size() >= 3 && p[0] == "s") { l.shelves.push_back({p[1], p[2]}); shelf = (int)l.shelves.size() - 1; }
    else if (p.size() >= 4 && p[0] == "t" && page) page->tabs.push_back({p[1], p[2], atoi(p[3].c_str())});
    else if (p.size() >= 4 && p[0] == "h") l.chips.push_back({p[1], p[2], atoi(p[3].c_str())});
    else if (p.size() >= 3 && p[0] == "m") l.message = p[1] + (p[2].empty() ? "" : "\n" + p[2]);
    else if (p.size() >= 3 && p[0] == "w") (page ? page->fields : l.fields).push_back({p[1], unescape(p[2])});
  }
  {   // keep only shelves with videos, numbered in order
    std::vector<int> map(l.shelves.size(), -1); std::vector<ShelfRec> kept;
    for (ItemRec& r : l.items) if (r.shelf >= 0 && map[r.shelf] < 0) { map[r.shelf] = (int)kept.size(); kept.push_back(l.shelves[r.shelf]); }
    for (ItemRec& r : l.items) if (r.shelf >= 0) r.shelf = map[r.shelf];
    l.shelves = kept;
  }
  finishItems(l);
  if (page) finishItems(page->playlist);
  for (CommentRec& r : l.comments) {
    r.c.id = r.id.c_str(); r.c.author = r.author.c_str(); r.c.channel_id = r.channelId.c_str(); r.c.avatar = r.avatar.c_str();
    r.c.published = r.published.c_str(); r.c.likes = r.likes.c_str(); r.c.reply_count = r.replies.c_str(); r.c.text = r.text.c_str();
    r.c.creator = r.flags & 1 ? 1 : 0; r.c.verified = r.flags & 2 ? 1 : 0; r.c.hearted = r.flags & 4 ? 1 : 0; r.c.pinned = r.flags & 8 ? 1 : 0;
    r.c.reply = r.level > 0 ? 1 : 0;
  }
}

// One script job in the shared session (same visitor and cookies as playback).
// The signed-in account (opt-in; bt_signin_*): <data>/account.bin, encrypted for the user where the platform can.
// After a runtime boots it is handed to the scripts, which refresh its access token when needed and from then on send
// it with every request to YouTube's API. No file: logged out. A refresh that fails leaves the call logged out.
static std::string accountFile(bt_core* c) { return c->data + "/account.bin"; }
static std::string webAccountFile(bt_core* c) { return c->data + "/web-account.bin"; }
// A sign-in just made is saved the way the other one is. On macOS, if the keychain does not give its key: as a file,
// and the person is asked about it again.
static bool saveNewSignin(bt_core* c, const std::string& file, const std::string& text) {
  std::lock_guard<std::mutex> l(c->stateMu);
  const bool sealed = secret_form(accountFile(c)) == 2 || secret_form(webAccountFile(c)) == 2;
  return (sealed && secret_save_as(file, text, true)) || secret_save_as(file, text, false);
}
static bool useAccount(bt_core* c, Runtime& rt) {
  std::string acc, now;
  { std::lock_guard<std::mutex> l(c->stateMu); if (!secret_load(accountFile(c), acc)) return false; }
  if (!rt.run("bt_use_account(" + jstr(acc) + ")", now)) { c->log("account: " + rt.err.substr(0, rt.err.find('\n')) + "; continuing logged out"); return false; }
  std::lock_guard<std::mutex> l(c->stateMu);
  if (now != acc && !secret_save(accountFile(c), now)) c->log("account: could not save the refreshed token");
  return true;
}

// Lists and pages run side by side, each in its own engine: only the account and session files are shared.
static bool runPage(bt_core* c, const std::string& expr, std::string& out) {
  Runtime rt;
  if (!rt.boot(SESSION_JS)) { t_err = "engine: " + rt.err; return false; }
  useAccount(c, rt);
  if (useWebAccount(c, rt)) renewWebIfDue(c, rt);
  const std::string sessFile = c->data + "/session-tv_simply.json";
  std::string saved; { std::lock_guard<std::mutex> l(c->stateMu); host_read(sessFile, saved); }
  std::string call = expr;
  const size_t at = call.find("$SAVED");
  if (at != std::string::npos) call.replace(at, 6, jstr(saved));
  const bool ok = rt.run(call, out);
  saveWebAccount(c, rt);   // YouTube rotates some of its cookies on any answer, refused ones included
  if (!ok) { t_err = rt.err.substr(0, rt.err.find('\n')); return false; }
  std::string st; if (rt.run("bt_state()", st)) { std::lock_guard<std::mutex> l(c->stateMu); host_write(sessFile, st); }
  return true;
}

static int runList(bt_core* c, const char* kind, const std::string& arg, bt_list** out) {
  if (!c || !out) return 1;
  *out = nullptr; t_err.clear();
  // The account's own lists, and their next pages ("tv:<token>"), come from the full TV client (tv.js) while
  // signed in with the TV token: the subscriptions feed, history, playlists, and the home page if there is no web
  // session (with one the web client's home is the signed-in one, chips included). Signed in only in the browser,
  // the web client gives them all.
  const bool account = !strcmp(kind, "subscriptions") || !strcmp(kind, "history") || !strcmp(kind, "playlists") || !strcmp(kind, "playlist");
  const bool tv = (account && bt_signed_in(c)) || (!strcmp(kind, "home") && bt_signed_in(c) && !bt_web_signed_in(c)) ||
                  (!strcmp(kind, "more") && arg.compare(0, 3, "tv:") == 0);
  const std::string fn = tv ? "bt_tv" : c->cfg.lists == 1 && !account ? "bt_list" : "bt_web";
  std::string v;
  if (!runPage(c, fn + "(" + jstr(kind) + "," + jstr(tv && arg.compare(0, 3, "tv:") == 0 ? arg.substr(3) : arg) + ",$SAVED)", v)) return 1;
  bt_list* l = new bt_list();
  parseLines(v, *l, nullptr);
  *out = l;
  return 0;
}

static bool imageHost(const std::string& url) {
  const std::string p = "https://";
  if (url.compare(0, p.size(), p) != 0) return false;
  const size_t end = url.find_first_of("/?#", p.size());
  const std::string host = url.substr(p.size(), end == std::string::npos ? std::string::npos : end - p.size());
  auto endsWith = [&](const std::string& s) { return host.size() > s.size() && host.compare(host.size() - s.size(), s.size(), s) == 0; };
  return endsWith(".ytimg.com") || endsWith(".ggpht.com") || host == "yt3.googleusercontent.com";
}

extern "C" {

int bt_search(bt_core* c, const char* query, bt_list** out) {
  if (!query || !*query) { t_err = "empty search"; return 1; }
  return runList(c, "search", query, out);
}
int bt_home(bt_core* c, bt_list** out) { return runList(c, "home", "", out); }
int bt_subscriptions(bt_core* c, bt_list** out) {
  if (c && !bt_signed_in(c) && !bt_web_signed_in(c)) { t_err = "not signed in"; if (out) *out = nullptr; return 1; }
  return runList(c, "subscriptions", "", out);
}
int bt_history(bt_core* c, bt_list** out) {
  if (c && !bt_signed_in(c) && !bt_web_signed_in(c)) { t_err = "not signed in"; if (out) *out = nullptr; return 1; }
  return runList(c, "history", "", out);
}
int bt_my_playlists(bt_core* c, bt_list** out) {
  if (c && !bt_signed_in(c) && !bt_web_signed_in(c)) { t_err = "not signed in"; if (out) *out = nullptr; return 1; }
  return runList(c, "playlists", "", out);
}
int bt_my_playlist(bt_core* c, const char* playlist_id, bt_list** out) {
  if (c && !bt_signed_in(c) && !bt_web_signed_in(c)) { t_err = "not signed in"; if (out) *out = nullptr; return 1; }
  return runList(c, "playlist", playlist_id ? playlist_id : "", out);
}
int bt_video_account(bt_core* c, const char* video_id, int* like, int* subscribed) {
  if (like) *like = 0;
  if (subscribed) *subscribed = 0;
  if (!c || !video_id) return 1;
  t_err.clear();
  const bool tv = bt_signed_in(c) != 0;   // signed in only in the browser, the web client answers
  if (!tv && !bt_web_signed_in(c)) { t_err = "not signed in"; return 1; }
  std::string v;
  if (!runPage(c, std::string(tv ? "bt_tv_state(" : "bt_web_state(") + jstr(video_id) + ",$SAVED)", v)) return 1;
  const std::vector<std::string> p = split(v, '\t');
  if (like && p.size() > 0) *like = atoi(p[0].c_str());
  if (subscribed && p.size() > 1) *subscribed = atoi(p[1].c_str());
  return 0;
}
static char* dupText(const std::string& s) { char* p = (char*)malloc(s.size() + 1); if (p) { memcpy(p, s.data(), s.size()); p[s.size()] = 0; } return p; }
int bt_subscribed_channels(bt_core* c, char** text) {
  if (!c || !text) return 1;
  *text = nullptr; t_err.clear();
  if (!bt_web_signed_in(c)) { t_err = "not signed in in the browser"; return 1; }
  std::string v, out;
  if (!runPage(c, "bt_web(\"channels\",\"\",$SAVED)", v)) return 1;
  for (const std::string& line : split(v, '\n')) if (line.size() > 2 && line[0] == 'u' && line[1] == '\t') out += line.substr(2) + "\n";
  *text = dupText(out);
  return *text ? 0 : 1;
}
int bt_video_playlists(bt_core* c, const char* video_id, char** text) {
  if (!c || !video_id || !text) return 1;
  *text = nullptr; t_err.clear();
  if (!bt_signed_in(c)) { t_err = "not signed in"; return 1; }
  std::string v;
  if (!runPage(c, "bt_tv_saves(" + jstr(video_id) + ",$SAVED)", v)) return 1;
  *text = dupText(v);
  return *text ? 0 : 1;
}
int bt_account_act(bt_core* c, const char* action, const char* id, const char* extra, char** result) {
  if (result) *result = nullptr;
  if (!c || !action || !id) return 1;
  t_err.clear();
  const bool tv = bt_signed_in(c) != 0;   // signed in only in the browser: likes and subscriptions (bt_web_act)
  if (!tv && !bt_web_signed_in(c)) { t_err = "not signed in"; return 1; }
  std::string v;
  if (!runPage(c, tv ? "bt_tv_act(" + jstr(action) + "," + jstr(id) + "," + jstr(extra ? extra : "") + ",$SAVED)"
                     : "bt_web_act(" + jstr(action) + "," + jstr(id) + ",$SAVED)", v)) return 1;
  if (result) *result = dupText(v);
  return 0;
}
int bt_sponsor_segments(bt_core* c, const char* video_id, const char* categories, char** text) {
  if (!c || !video_id || !text) return 1;
  *text = nullptr; t_err.clear();
  std::string v;
  if (!sponsorLookup(*c->net, video_id, categories ? categories : "sponsor", v, t_err)) return 1;
  *text = dupText(v);
  return *text ? 0 : 1;
}
int bt_list_count(const bt_list* l) { return l ? (int)l->items.size() : 0; }
const bt_item* bt_list_item(const bt_list* l, int i) { return l && i >= 0 && i < (int)l->items.size() ? &l->items[i].it : nullptr; }
const char* bt_list_message(const bt_list* l) { return l ? l->message.c_str() : ""; }
int bt_list_has_more(const bt_list* l) { return l && !l->more.empty(); }
int bt_list_more(bt_core* c, const bt_list* l, bt_list** out) {
  if (!l || l->more.empty()) { t_err = "no further page"; if (out) *out = nullptr; return 1; }
  return runList(c, "more", l->more, out);
}
void bt_list_free(bt_list* l) { delete l; }
const char* bt_list_field(const bt_list* l, const char* name) {
  if (!l || !name) return "";
  for (auto& f : l->fields) if (f.first == name) return f.second.c_str();
  return "";
}
int bt_list_comment_count(const bt_list* l) { return l ? (int)l->comments.size() : 0; }
const bt_comment* bt_list_comment(const bt_list* l, int i) { return l && i >= 0 && i < (int)l->comments.size() ? &l->comments[i].c : nullptr; }
int bt_comment_replies(bt_core* c, const bt_list* l, int i, bt_list** out) {
  if (!l || i < 0 || i >= (int)l->comments.size() || l->comments[i].repliesToken.empty()) { t_err = "no replies"; if (out) *out = nullptr; return 1; }
  return runList(c, "more", l->comments[i].repliesToken, out);
}
int bt_list_shelf_count(const bt_list* l) { return l ? (int)l->shelves.size() : 0; }
const char* bt_list_shelf(const bt_list* l, int i, const char** kind) {
  const bool ok = l && i >= 0 && i < (int)l->shelves.size();
  if (kind) *kind = ok ? l->shelves[i].kind.c_str() : "";
  return ok ? l->shelves[i].title.c_str() : "";
}
int bt_list_chip_count(const bt_list* l) { return l ? (int)l->chips.size() : 0; }
const char* bt_list_chip(const bt_list* l, int i, int* selected) {
  if (!l || i < 0 || i >= (int)l->chips.size()) { if (selected) *selected = 0; return ""; }
  if (selected) *selected = l->chips[i].selected;
  return l->chips[i].title.c_str();
}
int bt_list_chip_open(bt_core* c, const bt_list* l, int i, bt_list** out) {
  if (!l || i < 0 || i >= (int)l->chips.size()) { t_err = "no such chip"; if (out) *out = nullptr; return 1; }
  return l->chips[i].token.empty() ? bt_home(c, out) : runList(c, "more", l->chips[i].token, out);
}

static int webPage(bt_core* c, const char* kind, const std::string& arg, bt_page** out) {
  if (!c || !out) return 1;
  *out = nullptr; t_err.clear();
  std::string v;
  if (!runPage(c, "bt_web(" + jstr(kind) + "," + jstr(arg) + ",$SAVED)", v)) return 1;
  bt_page* p = new bt_page();
  parseLines(v, p->related, p);
  *out = p;
  return 0;
}
int bt_watch(bt_core* c, const char* video_id, bt_page** out) {
  if (!video_id || !*video_id) { t_err = "no video"; if (out) *out = nullptr; return 1; }
  return webPage(c, "watch", video_id, out);
}
int bt_watch_in(bt_core* c, const char* video_id, const char* playlist_id, int index, bt_page** out) {
  if (!video_id || !*video_id) { t_err = "no video"; if (out) *out = nullptr; return 1; }
  return webPage(c, "watch", std::string(video_id) + "\t" + (playlist_id ? playlist_id : "") + "\t" + std::to_string(index), out);
}
const bt_list* bt_page_playlist(const bt_page* p) { return p ? &p->playlist : nullptr; }
int bt_page_comments(bt_core* c, const bt_page* p, bt_list** out) {
  const char* tok = bt_page_field(p, "_comments");
  if (!*tok) { t_err = "no comments on this page"; if (out) *out = nullptr; return 1; }
  return runList(c, "more", tok, out);
}
int bt_playlist(bt_core* c, const char* playlist_id, bt_page** out) {
  if (!playlist_id || !*playlist_id) { t_err = "no playlist"; if (out) *out = nullptr; return 1; }
  return webPage(c, "playlist", playlist_id, out);
}
const char* bt_page_field(const bt_page* p, const char* name) {
  if (!p || !name) return "";
  for (auto& f : p->fields) if (f.first == name) return f.second.c_str();
  return "";
}
const bt_list* bt_page_related(const bt_page* p) { return p ? &p->related : nullptr; }
static int channelPage(bt_core* c, const std::string& arg, bt_page** out) {
  if (!c || !out) return 1;
  *out = nullptr; t_err.clear();
  std::string v;
  if (!runPage(c, "bt_web(\"channel\"," + jstr(arg) + ",$SAVED)", v)) return 1;
  bt_page* p = new bt_page();
  parseLines(v, p->related, p);
  *out = p;
  return 0;
}
int bt_channel(bt_core* c, const char* channel_id, bt_page** out) {
  if (!channel_id || !*channel_id) { t_err = "no channel"; if (out) *out = nullptr; return 1; }
  return channelPage(c, channel_id, out);
}
int bt_page_tab_count(const bt_page* p) { return p ? (int)p->tabs.size() : 0; }
const char* bt_page_tab(const bt_page* p, int i, int* selected) {
  const bool ok = p && i >= 0 && i < (int)p->tabs.size();
  if (selected) *selected = ok ? p->tabs[i].selected : 0;
  return ok ? p->tabs[i].title.c_str() : "";
}
int bt_channel_tab(bt_core* c, const bt_page* p, int i, bt_page** out) {
  if (!p || i < 0 || i >= (int)p->tabs.size()) { t_err = "no such tab"; if (out) *out = nullptr; return 1; }
  return channelPage(c, bt_page_field(p, "channel_id") + std::string("\t") + p->tabs[i].params, out);
}
void bt_page_free(bt_page* p) { delete p; }

int bt_caption_fetch(bt_core* c, const bt_video* v, int index, char** text, size_t* size) {
  if (!c || !text || !size) return 1;
  *text = nullptr; *size = 0; t_err.clear();
  const bt_caption* cp = bt_video_caption(v, index);
  if (!cp) { t_err = "no such subtitle track"; return 1; }
  HttpRequest rq; rq.url = cp->url; rq.timeoutSec = 30;
  rq.headers = {"user-agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36"};
  static thread_local Http http;
  if (http.getCaFile() != c->http.getCaFile()) http.setCaFile(c->http.getCaFile());
  HttpResponse rs;
  if (!http.perform(rq, rs)) { t_err = "subtitle request: " + rs.err; return 1; }
  if (rs.status != 200 || rs.body.empty()) { t_err = "subtitle request: HTTP " + std::to_string(rs.status) + (rs.body.empty() ? " (empty)" : ""); return 1; }
  *text = (char*)malloc(rs.body.size() + 1);
  if (!*text) { t_err = "out of memory"; return 1; }
  memcpy(*text, rs.body.data(), rs.body.size()); (*text)[rs.body.size()] = 0; *size = rs.body.size();
  return 0;
}

// A video thumbnail's address (i.ytimg.com/vi/<id>/<size>.jpg|webp, with or without its signed query): its WebP files in
// the fixed sizes that fit `width`, smallest first (the larger ones do not exist for every video).
static std::vector<std::string> webpFor(const std::string& url, int width) {
  static const std::regex re(R"(^https://i\.ytimg\.com/vi(?:_webp)?/([\w-]{11})/(?:mqdefault|hqdefault|sddefault|hq720|maxresdefault)\.(?:jpg|webp)(?:\?.*)?$)");
  std::smatch m;
  std::vector<std::string> out;
  if (width <= 0 || !std::regex_match(url, m, re)) return out;
  static const struct { int w; const char* name; } SIZES[] = {{320, "mqdefault"}, {480, "hqdefault"}, {640, "sddefault"}, {1280, "hq720"}};
  int first = 3;
  for (int i = 0; i < 4; i++) if (SIZES[i].w >= width) { first = i; break; }
  for (int i = first; i < 4; i++) out.push_back("https://i.ytimg.com/vi_webp/" + m[1].str() + "/" + SIZES[i].name + ".webp");
  return out;
}
unsigned long long bt_image_start(bt_core* c, const char* url, int width, bt_image_cb cb, void* user) {
  t_err.clear();
  if (!c || !url || !cb) { t_err = "bad arguments"; return 0; }
  if (!imageHost(url)) { t_err = "not a YouTube picture address"; return 0; }
  std::vector<std::string> urls = webpFor(url, width);
  urls.push_back(url);
  return c->net->picture(std::move(urls), cb, user);
}
void bt_image_cancel(bt_core* c, unsigned long long handle) { if (c && handle) c->net->cancel(handle); }
void bt_preconnect(bt_core* c) { if (c) c->net->preconnect({"https://i.ytimg.com/", "https://yt3.ggpht.com/"}); }
int bt_image(bt_core* c, const char* url, unsigned char** data, size_t* size) {
  if (!c || !url || !data || !size) return 1;
  *data = nullptr; *size = 0; t_err.clear();
  if (!imageHost(url)) { t_err = "not a YouTube picture address"; return 1; }
  HttpRequest rq; rq.url = url; rq.timeoutSec = 30;
  rq.headers = {"user-agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36"};
  static thread_local Http http;   // one connection per thread, as in bt_fetch
  if (http.getCaFile() != c->http.getCaFile()) http.setCaFile(c->http.getCaFile());
  HttpResponse rs;
  if (!http.perform(rq, rs)) { t_err = "picture request: " + rs.err; return 1; }
  if (rs.status != 200 || rs.body.empty()) { t_err = "picture request: HTTP " + std::to_string(rs.status); return 1; }
  *data = (unsigned char*)malloc(rs.body.size());
  if (!*data) { t_err = "out of memory"; return 1; }
  memcpy(*data, rs.body.data(), rs.body.size());
  *size = rs.body.size();
  return 0;
}
void bt_free(void* p) { free(p); }

// One viewing report: GET the address YouTube's player answer named, with the parameters its player adds.
static int report(bt_core* c, const bt_video* v, bool watchtime, const std::string& params) {
  if (!c || !v) return 1;
  t_err.clear();
  if (c->cfg.no_reports) return 0;
  std::string base = watchtime ? v->reportWatchtime : v->reportPlayback, cookie = v->cookie, ua = bt_video_field(v, "user_agent"), more;
  if (v->auth.empty() && bt_web_signed_in(c)) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    bt_video* m = const_cast<bt_video*>(v);
    if (!m->webAsked) {
      m->webAsked = true;
      std::string t;
      if (runPage(c, "bt_web_tracking(" + jstr(bt_video_field(v, "id")) + "," + jstr(v->cpn) + ",$SAVED)", t)) {
        const std::vector<std::string> p = split(t, '\t');
        if (p.size() >= 4) { m->webPlayback = p[0]; m->webWatchtime = p[1]; m->webCookie = p[2]; m->webUa = p[3]; }
      } else c->log("viewing report: " + t_err + "; this viewing will not reach the account's history");
      t_err.clear();
    }
    if (!v->webPlayback.empty()) { base = watchtime ? v->webWatchtime : v->webPlayback; cookie = v->webCookie; ua = v->webUa; more = "&el=detailpage"; }
  }
  if (base.empty()) { t_err = "no report address for this video"; return 1; }
  HttpRequest rq; rq.url = base + (base.find('?') == std::string::npos ? "?" : "&") + "ver=2&cpn=" + v->cpn + more + params; rq.timeoutSec = 30;
  rq.headers = {"user-agent: " + ua, "cookie: " + cookie};
  if (!v->auth.empty()) rq.headers.push_back("authorization: " + v->auth);
  static thread_local Http http;
  if (http.getCaFile() != c->http.getCaFile()) http.setCaFile(c->http.getCaFile());
  HttpResponse rs;
  if (!http.perform(rq, rs)) { t_err = "report: " + rs.err; return 1; }
  if (rs.status / 100 != 2) { t_err = "report: HTTP " + std::to_string(rs.status); return 1; }
  return 0;
}
static std::string secs(double s) { char b[32]; snprintf(b, sizeof b, "%.3f", s < 0 ? 0 : s); return b; }
// ---------------------------------------------------------------- account (opt-in sign-in)
struct bt_signin { std::string pending, code, url; int interval = 5; };

}  // extern "C" (GCC takes no C++ function declared before as a C one)
static bool runAccountJs(bt_core* c, const std::string& expr, std::string& out) {
  std::lock_guard<std::recursive_mutex> lock(c->mu);
  Runtime rt;
  if (!rt.boot(SESSION_JS)) { t_err = "engine: " + rt.err; return false; }
  if (!rt.run(expr, out)) { t_err = rt.err.substr(0, rt.err.find('\n')); return false; }
  return true;
}
static std::string jsonField(const std::string& json, const std::string& key) {   // flat string or number field
  const std::string k = "\"" + key + "\":";
  size_t p = json.find(k); if (p == std::string::npos) return "";
  p += k.size();
  if (p < json.size() && json[p] == '"') { std::string v; for (size_t i = p + 1; i < json.size() && json[i] != '"'; i++) { if (json[i] == '\\' && i + 1 < json.size()) i++; v += json[i]; } return v; }
  size_t e = json.find_first_of(",}", p); return json.substr(p, e == std::string::npos ? std::string::npos : e - p);
}

extern "C" {
int bt_signin_start(bt_core* c, bt_signin** out) {
  if (!c || !out) return 1;
  *out = nullptr; t_err.clear();
  std::string v;
  if (!runAccountJs(c, "bt_signin_start()", v)) return 1;
  bt_signin* s = new bt_signin();
  s->pending = v; s->code = jsonField(v, "user_code"); s->url = jsonField(v, "verification_url");
  s->interval = atoi(jsonField(v, "interval").c_str()); if (s->interval < 1) s->interval = 5;
  *out = s;
  return 0;
}
const char* bt_signin_code(const bt_signin* s) { return s ? s->code.c_str() : ""; }
const char* bt_signin_url(const bt_signin* s) { return s ? s->url.c_str() : ""; }
int bt_signin_interval(const bt_signin* s) { return s ? s->interval : 5; }
int bt_signin_poll(bt_core* c, bt_signin* s) {
  if (!c || !s) return 1;
  t_err.clear();
  std::string v;
  if (!runAccountJs(c, "bt_signin_poll(" + jstr(s->pending) + ")", v)) return 1;
  const std::string state = jsonField(v, "state");
  if (state == "pending") return 2;
  if (state == "slow_down") { s->interval += 5; return 2; }
  if (state == "denied") { t_err = "sign-in was declined"; return 1; }
  if (state == "expired") { t_err = "the code expired; start again"; return 1; }
  const size_t a = v.find("\"account\":");
  if (state != "done" || a == std::string::npos) { t_err = "unexpected sign-in answer"; return 1; }
  std::string acc = v.substr(a + 10); acc.pop_back();   // the object after "account": up to the closing brace of the answer
  if (!saveNewSignin(c, accountFile(c), acc)) { t_err = "could not save the account"; return 1; }
  c->accName.clear(); c->accHandle.clear(); c->accPhoto.clear(); c->accChannel = 0;
  return 0;
}
void bt_signin_free(bt_signin* s) { delete s; }

// ---------------------------------------------------------------- web sign-in (bt_chrome.cpp, account.js)
}  // extern "C"
static bool useWebAccount(bt_core* c, Runtime& rt) {
  std::string acc, v;
  { std::lock_guard<std::mutex> l(c->stateMu); if (!secret_load(webAccountFile(c), acc)) return false; }
  if (!rt.run("bt_use_web_account(" + jstr(acc) + ")", v)) { c->log("web account: " + rt.err.substr(0, rt.err.find('\n')) + "; continuing without it"); return false; }
  return true;
}
// Saves what this call changed in the web session onto the file as it is now (other calls may have saved meanwhile);
// nothing if the session was removed meanwhile (signed out).
static bool saveWebAccount(bt_core* c, Runtime& rt) {
  std::lock_guard<std::mutex> l(c->stateMu);
  std::string cur, now;
  if (!secret_load(webAccountFile(c), cur)) return false;
  if (rt.run("bt_web_account_state(" + jstr(cur) + ")", now) && !now.empty() && !secret_save(webAccountFile(c), now)) { c->log("web account: could not save the renewed cookies"); return false; }
  return true;
}
// The daily renewal of the web session's cookies, before a call uses them: once for all the calls starting together
// (the first renews; the others wait, then take its cookies).
static void renewWebIfDue(bt_core* c, Runtime& rt) {
  std::string due;
  if (!rt.run("bt_web_renew_due()", due) || due != "1") return;
  std::lock_guard<std::mutex> l(c->renewMu);
  if (!useWebAccount(c, rt) || !rt.run("bt_web_renew_due()", due) || due != "1") return;   // renewed meanwhile
  std::string why;
  if (!rt.run("bt_web_renew()", why)) why = rt.err.substr(0, rt.err.find('\n'));
  if (!why.empty()) c->log("web account: renewal: " + why);
  saveWebAccount(c, rt);
}
extern "C" {
int bt_web_signin(bt_core* c) {
  if (!c) return 1;
  t_err.clear();
  std::string cookies, ua, err;
  const std::string start = "https://accounts.google.com/ServiceLogin?service=youtube&uilel=3&passive=true&hl=en"
                            "&continue=https%3A%2F%2Fwww.youtube.com%2Fsignin%3Faction_handle_signin%3Dtrue%26app%3Ddesktop%26hl%3Den%26next%3D%252F";
  if (!chrome_signin(c->data + "/signin-browser", start, [c](const std::string& s) { c->log("web sign-in: " + s); }, cookies, ua, err)) { t_err = err; return 1; }
  std::lock_guard<std::recursive_mutex> lock(c->mu);
  Runtime rt; std::string v;
  if (!rt.boot(SESSION_JS)) { t_err = "engine: " + rt.err; return 1; }
  if (!rt.run("bt_use_web_account(" + jstr("{\"ua\":" + jstr(ua) + ",\"cookies\":" + cookies + "}") + ")", v) || !rt.run("bt_web_account_state()", v) || v.empty()) {
    t_err = "the browser's session was not usable: " + rt.err.substr(0, rt.err.find('\n')); return 1;
  }
  if (!saveNewSignin(c, webAccountFile(c), v)) { t_err = "could not save the web session"; return 1; }
  return 0;
}
#ifndef _WIN32
void bt_web_signin_end(bt_core*, int read) { chrome_signin_end(read != 0); }
int bt_web_signin_reading(bt_core*) { return chrome_signin_reading() ? 1 : 0; }
#else
void bt_web_signin_end(bt_core*, int) {}
int bt_web_signin_reading(bt_core*) { return 0; }
#endif
int bt_web_renew(bt_core* c) {
  if (!c) return 1;
  t_err.clear();
  std::lock_guard<std::mutex> lock(c->renewMu);
  Runtime rt; std::string v;
  if (!rt.boot(SESSION_JS)) { t_err = "engine: " + rt.err; return 1; }
  if (!useWebAccount(c, rt)) { t_err = "not signed in on the web"; return 1; }
  const bool ok = rt.run("bt_web_renew()", v);
  saveWebAccount(c, rt);
  if (!ok) { t_err = rt.err.substr(0, rt.err.find('\n')); return 1; }
  if (!v.empty()) { t_err = v; return 1; }
  return 0;
}
int bt_web_allow_cookies(bt_core* c) {
  if (!c) return 1;
  t_err.clear();
  std::lock_guard<std::mutex> lock(c->renewMu);
  Runtime rt; std::string v;
  if (!rt.boot(SESSION_JS)) { t_err = "engine: " + rt.err; return 1; }
  if (!useWebAccount(c, rt)) { t_err = "not signed in on the web"; return 1; }
  if (!rt.run("bt_web_allow_cookies()", v)) { t_err = rt.err.substr(0, rt.err.find('\n')); return 1; }
  if (!saveWebAccount(c, rt)) { t_err = "the choice could not be saved"; return 1; }
  c->log("web session: YouTube's cookies accepted in BoxTube");
  return 0;
}
int bt_web_signed_in(bt_core* c) { std::string a; return c && secret_load(webAccountFile(c), a) ? 1 : 0; }
int bt_web_signout(bt_core* c) {
  if (!c) return 1;
  t_err.clear();
  if (!bt_web_signed_in(c)) return 0;
  if (!secret_remove(webAccountFile(c))) { t_err = "could not remove the web session file"; return 1; }
  return 0;
}

int bt_signin_storage(bt_core* c) {
  if (!c) return 0;
  std::lock_guard<std::mutex> l(c->stateMu);
  const int a = secret_form(accountFile(c)), w = secret_form(webAccountFile(c));
  return a == 1 || w == 1 ? 1 : a > w ? a : w;
}
#ifdef __APPLE__
static const char KEYRING_REFUSED[] = "macOS did not give BoxTube its keychain key";
#else
static const char KEYRING_REFUSED[] = "the system's keyring (KWallet, GNOME Keyring) did not give BoxTube a key";
#endif
int bt_set_signin_storage(bt_core* c, int encrypted) {
  if (!c) return 1;
  t_err.clear();
  std::lock_guard<std::mutex> l(c->stateMu);
  for (const std::string& f : {accountFile(c), webAccountFile(c)}) {
    const int form = secret_form(f);
    std::string text;
    if (!form || form == (encrypted ? 2 : 1)) continue;
    if (!secret_load(f, text) || !secret_save_as(f, text, encrypted != 0)) { t_err = encrypted ? KEYRING_REFUSED : "could not save the sign-in"; return 1; }
  }
  return 0;
}

int bt_signed_in(bt_core* c) { std::string a; return c && secret_load(accountFile(c), a) ? 1 : 0; }
int bt_account_info(bt_core* c, const char** name, const char** handle, const char** photo) {
  if (!c) return 1;
  t_err.clear();
  Runtime rt; std::string v;
  if (!rt.boot(SESSION_JS)) { t_err = "engine: " + rt.err; return 1; }
  const bool tv = useAccount(c, rt), web = useWebAccount(c, rt);
  if (web) renewWebIfDue(c, rt);
  if (!tv && !web) { t_err = "not signed in"; return 1; }
  const bool ok = rt.run("bt_account_info()", v);
  if (web) saveWebAccount(c, rt);
  if (!ok) { t_err = rt.err.substr(0, rt.err.find('\n')); return 1; }
  const std::vector<std::string> p = split(v, '\t');
  c->accName = p.size() > 0 ? p[0] : ""; c->accHandle = p.size() > 1 ? p[1] : ""; c->accPhoto = p.size() > 2 ? p[2] : "";
  c->accChannel = p.size() > 3 && p[3] == "1" ? 1 : 0;
  if (name) *name = c->accName.c_str();
  if (handle) *handle = c->accHandle.c_str();
  if (photo) *photo = c->accPhoto.c_str();
  return 0;
}
int bt_account_has_channel(bt_core* c) { return c ? c->accChannel : 0; }
int bt_signout(bt_core* c) {
  if (!c) return 1;
  t_err.clear();
  std::string acc, v;
  if (!secret_load(accountFile(c), acc)) return 0;
  if (!runAccountJs(c, "bt_signout(" + jstr(acc) + ")", v)) c->log("sign-out: " + t_err + " (the token stays valid until it is removed at myaccount.google.com)");
  else if (!v.empty()) c->log("sign-out: " + v + " (the token stays valid until it is removed at myaccount.google.com)");
  t_err.clear();
  c->accName.clear(); c->accHandle.clear(); c->accPhoto.clear(); c->accChannel = 0;
  if (!secret_remove(accountFile(c))) { t_err = "could not remove the account file"; return 1; }
  return 0;
}

int bt_report_start(bt_core* c, const bt_video* v) { return report(c, v, false, ""); }
int bt_report_watched(bt_core* c, const bt_video* v, double from, double to, double position, int paused, int final) {
  return report(c, v, true, "&cmt=" + secs(position) + "&st=" + secs(from) + "&et=" + secs(to) +
                "&state=" + (paused || final ? "paused" : "playing") + (final ? "&final=1" : ""));
}

}  // extern "C"
