// BoxTube common engine harness. Usage:
//   bt-<engine> <scenario> [args] [--heap-mb N] [--json out.jsonl] [--label text]
// Scenarios:
//   info                               engine/version, idle memory after init
//   player <player.js> [--pre file]    cold: boot, preprocess, load, solve n+sig (known inputs)
//   player-cached <pre.js>             cache hit: boot core only, load preprocessed, solve
//   player-slim <player.js> [--pre <prefix>]   native slicer: scan, lazy load, record, slim; writes <prefix>.{lazy,slim}.js
//   player-slim-cached <prefix> [player.js]   load <prefix>.slim.js from an earlier run, solve; with player.js, a slim
//                                      file that fails is rejected and rebuilt (test: player-slim ... --drop <n>)
//   bg <dir> [--live] [--bind id,...]  BotGuard: load VM, init challenge, snapshot, (live) integrity + mint
//   att <dir> [--bind id,...]          WEB integrity flow: page challenge, snapshot, att/log, mint
//   cycle <player.js> <dir> <N>        lifecycle: N x (create runtime, player work, BotGuard snapshot, destroy)
//   overlap <pre.js> <dir> <N>         persistent BotGuard runtime + N temporary player runtimes
//   runaway                            while(true){} must be interrupted by the watchdog
//   oom                                allocate until the engine heap limit trips; must fail cleanly
// Every stage prints one JSON object per line: wall/cpu ms, working set, private bytes, engine heap.
#include "engine.h"
#include "platform.h"
#include "slicer.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

static std::string g_root = ".";
static std::string g_label;
static FILE* g_json = nullptr;
static std::vector<std::string> g_logs;

void host_log(const std::string& s) { g_logs.push_back(s); if (getenv("BT_VERBOSE")) fprintf(stderr, "%s\n", s.c_str()); }
double host_now() { return plat_now_ms(); }
double host_random() { return plat_random(); }
static std::string resolve(const std::string& p) {
  if (p.size() > 1 && (p[1] == ':' || p[0] == '/' || p[0] == '\\')) return p;
  return g_root + "/" + p;
}
bool host_read(const std::string& path, std::string& out) {
  std::ifstream f(resolve(path), std::ios::binary);
  if (!f) return false;
  std::stringstream ss; ss << f.rdbuf(); out = ss.str();
  return true;
}
bool host_write(const std::string& path, const std::string& text) {
  plat_mkdirs_for(resolve(path));
  std::ofstream f(resolve(path), std::ios::binary);
  if (!f) return false;
  f.write(text.data(), (std::streamsize)text.size());
  return true;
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

struct Meter {
  double wall0, cpu0;
  void start() { wall0 = plat_now_ms(); cpu0 = plat_cpu_ms(); }
};

static int g_failures = 0;
static std::string g_lastFail;   // "<stage>: <value>" of the last failed stage
static void emit(Engine* e, const char* scenario, const std::string& stage, const Meter& m, bool ok, const std::string& value, const std::string& extra = "") {
  if (!ok) g_lastFail = stage + ": " + value;
  PlatMem mem = plat_mem();
  HeapStats hs = e ? e->heapStats() : HeapStats();
  std::string v = value.size() > 160 ? value.substr(0, 160) + "..." : value;
  char buf[640];
  snprintf(buf, sizeof buf,
           "\"wall_ms\":%.2f,\"cpu_ms\":%.2f,\"ws_kb\":%lld,\"private_kb\":%lld,\"peak_ws_kb\":%lld,\"peak_private_kb\":%lld,\"heap_used_kb\":%lld,\"heap_cap_kb\":%lld",
           plat_now_ms() - m.wall0, plat_cpu_ms() - m.cpu0, mem.ws / 1024, mem.priv / 1024, mem.peakWs / 1024, mem.peakPriv / 1024,
           hs.used < 0 ? -1LL : hs.used / 1024, hs.capacity < 0 ? -1LL : hs.capacity / 1024);
  std::string line = std::string("{\"engine\":") + jstr(e ? e->name() : "none") + ",\"arch\":" + jstr(plat_arch()) + ",\"label\":" + jstr(g_label) +
                     ",\"scenario\":" + jstr(scenario) + ",\"stage\":" + jstr(stage) + ",\"ok\":" + (ok ? "true" : "false") + "," + buf +
                     ",\"value\":" + jstr(v) + extra + "}";
  puts(line.c_str()); fflush(stdout);
  if (g_json) { fputs(line.c_str(), g_json); fputc('\n', g_json); fflush(g_json); }
  if (!ok) g_failures++;
}

static const char* g_scenario = "";
void harness_hang_abort() {   // called from the watchdog thread
  Meter m; m.start();
  emit(nullptr, g_scenario, "hang_process_killed", m, false, "engine did not stop within 4 s of the interrupt request; process terminated by watchdog");
  if (g_json) fflush(g_json);
  plat_exit_now(3);
}

// ---- runtime wrapper: engine + shared scripts + task loop ----
struct Runtime {
  Engine* e = nullptr;
  std::string err;
  bool boot(const EngineOptions& opt, const std::vector<std::string>& scripts) {
    e = createEngine();
    if (!e->init(opt, err)) return false;
    if (!scripts.empty()) {   // host facts the shim cannot get from a small engine: the zone's English long names
      static const std::string tz = plat_tznames();
      std::string out;
      if (!tz.empty() && !getenv("BT_NO_TZNAME")) e->eval("globalThis.__BT_TZNAME=" + jstr(tz) + ";", "host-prelude", out, err);
    }
    for (auto& s : scripts) {
      std::string src, out;
      if (!host_read("harness/js/" + s, src)) { err = "cannot read " + s; return false; }
      if (!e->eval(src, s, out, err)) { err = s + ": " + err; return false; }
    }
    return true;
  }
  // Runs driver task `expr` to completion: pump jobs, run timers, sleep until next timer.
  bool run(const std::string& expr, std::string& value, double timeoutMs = 120000, double* waited = nullptr) {
    std::string out;
    double t0 = plat_now_ms(), slept = 0;
    plat_watchdog_arm(e, timeoutMs);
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
      if (s > 0) { plat_sleep_ms(s); slept += s; }
    }
    plat_watchdog_disarm();
    if (!ok && e->supportsInterrupt()) e->clearInterrupt();
    if (waited) *waited = slept;
    return ok;
  }
  void destroy() { delete e; e = nullptr; }
};

static const std::vector<std::string> CORE = {"shim.js", "driver.js"};
static const std::vector<std::string> PLAYER_COLD = {"shim.js", "vendor/ytsolver.js", "driver.js"};
static const std::vector<std::string> BG = {"shim.js", "dom-data.js", "dom-ifaces.js", "dom.js", "driver.js"};
static const char* SIG_IN_EXPR = "(function(){var s='';for(var i=0;i<0x6b;i++)s+=String.fromCharCode(i);return s})()";
static const char* HEX = "(function(s){var o='';for(var i=0;i<s.length;i++){var h=s.charCodeAt(i).toString(16).toUpperCase();o+=h.length<2?'0'+h:h}return o})";

#define STAGE(rt, scen, name, expr)                                   \
  do { Meter m_; m_.start(); std::string v_; bool ok_ = (rt).run(expr, v_); \
       emit((rt).e, scen, name, m_, ok_, ok_ ? v_ : (rt).err); if (!ok_) return false; last = v_; } while (0)

static bool solveStages(Runtime& rt, const char* scen) {
  std::string last;
  STAGE(rt, scen, "n_first", "yt_solve('n','rYKKd90cGmViBQaX')");
  STAGE(rt, scen, "n_warm", "yt_solve('n','rYKKd90cGmViBQaX')");
  STAGE(rt, scen, "sig", std::string(HEX) + "(yt_solve('sig'," + SIG_IN_EXPR + "))");
  { Meter m; m.start(); std::string v; bool ok = true;
    for (int i = 0; i < 100 && ok; i++) ok = rt.run("yt_solve('n','rYKKd90cGmViBQa" + std::string(1, (char)('A' + i % 26)) + "')", v);
    emit(rt.e, scen, "n_x100", m, ok, ok ? v : rt.err); }
  return true;
}

static bool scenarioPlayer(const EngineOptions& opt, const std::string& player, const std::string& pre) {
  Runtime rt; Meter m; std::string last; m.start();
  bool ok = rt.boot(opt, PLAYER_COLD);
  emit(rt.e, "player", "boot", m, ok, ok ? rt.e->version() : rt.err);
  if (!ok) return false;
  STAGE(rt, "player", "preprocess", "yt_preprocess(" + jstr(player) + "," + jstr(pre) + ")");
  STAGE(rt, "player", "load", "yt_load(" + jstr(pre) + ")");
  if (!solveStages(rt, "player")) return false;
  m.start(); rt.e->collectGarbage(); emit(rt.e, "player", "after_gc", m, true, "");
  m.start(); rt.run("yt_unload()", last); rt.e->collectGarbage(); emit(rt.e, "player", "after_unload_gc", m, true, "");
  m.start(); rt.destroy(); emit(nullptr, "player", "after_destroy", m, true, "");
  return true;
}

// Device-only path (report/notes-player-slicing.md): native token scan -> lazy player -> record one n and one
// signature -> slim player; then a fresh engine loads the slim file. No solver bundle, no syntax tree.
// With slimOnly the first half is skipped and <prefix>.slim.js from an earlier run is loaded (the cached case). If
// that file fails to load or a solve throws (a function that was cut got called) and the player path is known, the
// slim file is rejected and the full flow runs again, recording the failing challenge as well (alsoRecord).
// drop > 0 is a test hook: the slim file is written without the last <drop> recorded bodies, to provoke that case.
static bool scenarioPlayerSlim(const EngineOptions& opt, const std::string& player, const std::string& prefix, bool slimOnly, int drop = 0, const std::string& alsoRecord = "", bool noStrict = false, bool quick = false) {
  const char* SC = "player-slim";
  std::string last; Meter m;
  if (!slimOnly) {
    std::string src, err; m.start();
    bool ok = host_read(player, src);
    emit(nullptr, SC, "read", m, ok, ok ? std::to_string(src.size()) + " bytes" : "cannot read " + player);
    if (!ok) return false;
    Slicer sl; m.start(); ok = sl.scan(src, err, !noStrict);
    emit(nullptr, SC, "scan", m, ok, ok ? "entry " + sl.entryCall + " (" + sl.entryHow + "), " + std::to_string(sl.tokenCount) + " tokens, " + std::to_string(sl.statementCount) + " statements, " + std::to_string(sl.lazyBodies) + " bodies, " + std::to_string(sl.candidates.size()) + " entry candidates" : err);
    if (!ok) return false;
    m.start(); { std::string lazy = sl.lazy(); ok = host_write(prefix + ".lazy.js", lazy); emit(nullptr, SC, "lazy_emit", m, ok, std::to_string(lazy.size()) + " bytes"); }
    if (!ok) return false;
    std::vector<int> used;
    { Runtime rt; m.start(); ok = rt.boot(opt, CORE);
      emit(rt.e, SC, "boot", m, ok, ok ? rt.e->version() : rt.err);
      if (!ok) return false;
      STAGE(rt, SC, "lazy_load", "yt_load_plain(" + jstr(prefix + ".lazy.js") + ")");
      // Entry check: the candidate must behave like the entry (driver.js yt_entry_check). The first one normally does.
      // If not, the others are tried, each in a clean engine (a wrong one may leave the player in any state); the
      // lazy file is then rebuilt around the winner. If none passes, a strict-rule answer is kept, unchecked.
      { m.start(); const std::string load = "yt_load_plain(" + jstr(prefix + ".lazy.js") + ")";
        auto check = [&](Runtime& r, size_t i) { std::string v; if (!r.run("yt_entry_check(" + jstr(sl.candidates[i].call) + "," + jstr(sl.candidates[i].setup) + ")", v)) v = "no: " + r.err; return v; };
        const size_t n = sl.candidates.size(); size_t win = 0, tried = 1; const std::string firstWhy = check(rt, 0); bool pass = firstWhy == "ok";
        if (!pass) {
          rt.destroy();   // one engine at a time: this path must not raise the memory peak
          for (size_t i = 1; !pass && i < n; i++) {
            Runtime t; std::string v;
            if (t.boot(opt, CORE) && t.run(load, v)) { tried++; if (check(t, i) == "ok") { win = i; pass = true; } }
            t.destroy();
          }
          std::string v; bool up = true;
          if (pass) { sl.useCandidate(win); up = host_write(prefix + ".lazy.js", sl.lazy()); }
          up = up && rt.boot(opt, CORE) && rt.run(load, v);
          if (pass) pass = up && check(rt, win) == "ok";
          if (!up) { emit(rt.e, SC, "entry_check", m, false, "could not reload the lazy player: " + rt.err); return false; }
        }
        const bool strictFirst = sl.candidates[0].how.compare(0, 5, "loose") != 0;
        std::string val = pass ? "ok: " + sl.entryCall + " (" + sl.entryHow + "), candidate " + std::to_string(win + 1) + " of " + std::to_string(n) + (win ? "; first candidate: " + firstWhy : "")
                               : "no candidate passed (" + std::to_string(tried) + " of " + std::to_string(n) + " tried); first candidate: " + firstWhy + (strictFirst ? "; keeping the strict answer unchecked" : "");
        ok = (pass || strictFirst) && rt.e;
        emit(rt.e, SC, "entry_check", m, ok, val);
        if (!ok) return false; }
      STAGE(rt, SC, "record", std::string("(yt_solve('n','rYKKd90cGmViBQaX'),yt_solve('sig',") + SIG_IN_EXPR + ")," + (alsoRecord.empty() ? "" : alsoRecord + ",") + "yt_lazy().used.join(','))");
      for (size_t i = 0; i < last.size();) { size_t j = last.find(',', i); if (j == std::string::npos) j = last.size(); used.push_back(atoi(last.substr(i, j - i).c_str())); i = j + 1; }
      m.start(); rt.destroy(); emit(nullptr, SC, "lazy_destroy", m, true, std::to_string(used.size()) + " bodies ran"); }
    if (drop > 0) used.resize(used.size() > (size_t)drop ? used.size() - drop : 0);
    m.start(); { std::string slim = sl.slim(used); ok = host_write(prefix + ".slim.js", slim); emit(nullptr, SC, "slim_emit", m, ok, std::to_string(slim.size()) + " bytes"); }
    if (!ok) return false;
  }
  Runtime rt; m.start(); bool ok = rt.boot(opt, CORE);
  emit(rt.e, SC, slimOnly ? "boot" : "boot_slim", m, ok, ok ? rt.e->version() : rt.err);
  if (!ok) return false;
  if (drop > 0) { m.start(); rt.destroy(); emit(nullptr, SC, "after_destroy", m, true, "slim written without the last " + std::to_string(drop) + " recorded bodies; not verified"); return true; }
  if (slimOnly && !player.empty()) {   // probe quietly first, so that a rejected slim file is an event and not a failure
    const std::string probes[] = {"yt_load_plain(" + jstr(prefix + ".slim.js") + ")", "yt_solve('n','rYKKd90cGmViBQaX')", std::string("yt_solve('sig',") + SIG_IN_EXPR + ")"};
    for (const std::string& p : probes) {
      std::string v; m.start();
      if (rt.run(p, v)) continue;
      std::string why = rt.err; emit(rt.e, SC, "slim_rejected", m, true, why);
      rt.destroy();
      return scenarioPlayerSlim(opt, player, prefix, false, 0, &p == &probes[0] ? std::string() : p, false, quick);
    }
  }
  STAGE(rt, SC, "slim_load", "yt_load_plain(" + jstr(prefix + ".slim.js") + ")");
  if (quick) {
    STAGE(rt, SC, "n_first", "yt_solve('n','rYKKd90cGmViBQaX')");
    STAGE(rt, SC, "sig", std::string(HEX) + "(yt_solve('sig'," + SIG_IN_EXPR + "))");
    m.start(); rt.destroy(); emit(nullptr, SC, "after_destroy", m, true, "");
    return true;
  }
  if (!solveStages(rt, SC)) return false;
  m.start(); rt.destroy(); emit(nullptr, SC, "after_destroy", m, true, "");
  return true;
}

static bool scenarioPlayerCached(const EngineOptions& opt, const std::string& pre) {
  Runtime rt; Meter m; std::string last; m.start();
  bool ok = rt.boot(opt, PLAYER_COLD);  // solver bundle still needed for getFromPrepared
  emit(rt.e, "player-cached", "boot", m, ok, ok ? rt.e->version() : rt.err);
  if (!ok) return false;
  STAGE(rt, "player-cached", "load", "yt_load(" + jstr(pre) + ")");
  if (!solveStages(rt, "player-cached")) return false;
  m.start(); rt.destroy(); emit(nullptr, "player-cached", "after_destroy", m, true, "");
  return true;
}

// solve <player.js> <challenges.json> <out.json>: cold preprocess (or --pre cache hit) then batch solve.
static bool scenarioSolve(const EngineOptions& opt, const std::string& player, const std::string& pre, bool cached, const std::string& in, const std::string& outp) {
  Runtime rt; Meter m; std::string last; m.start();
  bool ok = rt.boot(opt, PLAYER_COLD);
  emit(rt.e, "solve", "boot", m, ok, ok ? rt.e->version() : rt.err);
  if (!ok) return false;
  if (!cached) STAGE(rt, "solve", "preprocess", "yt_preprocess(" + jstr(player) + "," + jstr(pre) + ")");
  STAGE(rt, "solve", "load", "yt_load(" + jstr(pre) + ")");
  STAGE(rt, "solve", "solve_batch", "yt_solve_file(" + jstr(in) + "," + jstr(outp) + ")");
  rt.destroy();
  return true;
}

// Bytecode cache: compile the preprocessed player to an engine blob once, then load the blob in a
// fresh runtime (no solver bundle, no JS parser needed on the hot path).
static bool scenarioPlayerBc(const EngineOptions& opt, const std::string& pre, const std::string& blobPath) {
  std::string src, blob, err, out, last;
  bool loadOnly = pre == "-";   // "-" = blob already exists: measure the load path alone in this process
  if (!loadOnly && !host_read(pre, src)) { fprintf(stderr, "cannot read %s\n", pre.c_str()); return false; }
  src = "globalThis.__pre=function(_result){" + src + "\n};";
  if (!loadOnly) { Runtime rt; Meter m; m.start();
    bool ok = rt.boot(opt, {});
    ok = ok && rt.e->compileToCache(src, "pre.js", blob, err);
    char ex[64]; snprintf(ex, sizeof ex, ",\"blob_kb\":%d,\"source_kb\":%d", (int)(blob.size() / 1024), (int)(src.size() / 1024));
    emit(rt.e, "player-bc", "compile_to_cache", m, ok, ok ? "ok" : (rt.err + err), ex);
    rt.destroy();
    if (!ok) return false;
    host_write(blobPath, blob); }
  plat_reset_peaks();
  Runtime rt; Meter m; m.start();
  bool ok = rt.boot(opt, CORE);
  emit(rt.e, "player-bc", "boot", m, ok, ok ? "" : rt.err);
  if (!ok) return false;
  m.start(); blob.clear(); host_read(blobPath, blob);
  ok = rt.e->evalCache(blob, "pre.bc", out, err);
  emit(rt.e, "player-bc", "load_blob", m, ok, ok ? "ok" : err);
  if (!ok) return false;
  { std::string().swap(blob); std::string().swap(src); }
  STAGE(rt, "player-bc", "adopt", "yt_adopt()");
  if (!solveStages(rt, "player-bc")) return false;
  rt.destroy();
  return true;
}

static bool bgStages(Runtime& rt, const char* scen, const std::string& dir, bool live, const std::string& binds, std::string* tokensOut) {
  std::string last, resp;
  STAGE(rt, scen, "vm_load", "bg_load(" + jstr(dir + "/botguard-interpreter.js") + ")");
  STAGE(rt, scen, "challenge_init", "bg_init(" + jstr(dir + "/botguard-challenge.json") + ")");
  STAGE(rt, scen, "snapshot", "bg_snapshot()");
  resp = last;
  if (!live) return true;
  Meter m; m.start();
  std::string body, herr;
  std::string payload = "[\"O43z0dpjhgX20SCx4KAo\"," + jstr(resp) + "]";
  bool ok = plat_http_post_json("www.youtube.com", "/api/jnn/v1/GenerateIT", payload, body, herr);
  std::string it;
  if (ok) {  // response: ["<integrityToken>", ttl, refresh, "<fallback>"]; null first element = rejected
    if (body.size() > 2 && body[1] == '"') { size_t e = body.find('"', 2); it = body.substr(2, e - 2); }
    else { ok = false; herr = "attestation rejected by server (no integrity token): " + body.substr(0, 60); }
  }
  char ex[64]; snprintf(ex, sizeof ex, ",\"network\":true,\"integrity_chars\":%d", (int)it.size());
  emit(rt.e, scen, "integrity_token", m, ok, ok ? "issued" : herr, ex);
  if (!ok) return false;
  STAGE(rt, scen, "minter", "bg_minter(" + jstr(it) + ")");
  std::string all;
  size_t p = 0; int idx = 0;
  while (p <= binds.size()) {
    size_t q = binds.find(',', p); if (q == std::string::npos) q = binds.size();
    std::string b = binds.substr(p, q - p); p = q + 1;
    if (b.empty()) continue;
    STAGE(rt, scen, idx == 0 ? "mint_first" : "mint_warm", "bg_mint(" + jstr(b) + ")");
    all += b + "=" + last + "\n"; idx++;
  }
  if (tokensOut) *tokensOut = all;
  return true;
}

static bool scenarioBg(const EngineOptions& opt, const std::string& dir, bool live, const std::string& binds, const std::string& tokenFile) {
  Runtime rt; Meter m; m.start();
  bool ok = rt.boot(opt, BG);
  emit(rt.e, "bg", "boot", m, ok, ok ? rt.e->version() : rt.err);
  if (!ok) return false;
  std::string tokens;
  ok = bgStages(rt, "bg", dir, live, binds, &tokens);
  if (ok && !tokenFile.empty()) host_write(tokenFile, tokens);
  std::string t; rt.e->eval("__touched()", "touched", t, rt.err);
  m.start(); rt.e->collectGarbage(); emit(rt.e, "bg", "after_gc", m, true, t);
  m.start(); rt.destroy(); emit(nullptr, "bg", "after_destroy", m, true, "");
  return ok;
}

// att <dir>: the current WEB flow. <dir> holds the interpreter, the watch-page challenge, att-page.json (binding,
// EVENT_ID, page URL) and the att/log request pieces written by harness/ref/accept.mjs (headers, body before/after
// the snapshot string). The att/log call is made here, natively; the reply's integrity token feeds the minter.
static bool scenarioAtt(const EngineOptions& opt, const std::string& dir, const std::string& binds, const std::string& tokenFile) {
  Runtime rt; Meter m; std::string last; m.start();
  bool ok = rt.boot(opt, BG);
  emit(rt.e, "att", "boot", m, ok, ok ? rt.e->version() : rt.err);
  if (!ok) return false;
  STAGE(rt, "att", "page", "att_page(" + jstr(dir + "/att-page.json") + ")");
  STAGE(rt, "att", "vm_load", "bg_load(" + jstr(dir + "/botguard-interpreter.js") + ")");
  STAGE(rt, "att", "challenge_init", "att_init(" + jstr(dir + "/botguard-challenge.json") + ",0)");
  STAGE(rt, "att", "snapshot", "att_snapshot()");
  std::string snap = last, hdrs, pre, post, body, herr, it;
  if (!host_read(dir + "/att-headers.txt", hdrs) || !host_read(dir + "/att-body-pre.txt", pre) || !host_read(dir + "/att-body-post.txt", post)) { fprintf(stderr, "att request files missing in %s\n", dir.c_str()); return false; }
  m.start();
  ok = plat_http_post_json("www.youtube.com", "/youtubei/v1/att/log?prettyPrint=false", pre + jstr(snap) + post, body, herr, hdrs);
  if (ok) {
    const std::string key = "\"integrityToken\":\"";
    size_t p = body.rfind(key);
    if (p == std::string::npos) { ok = false; herr = "no integrity token in att/log reply: " + body.substr(0, 80); }
    else { p += key.size(); it = body.substr(p, body.find('"', p) - p); }
  }
  int pad = 0; for (char c : it) if (c == '=' || c == '.') pad++;
  char ex[128]; snprintf(ex, sizeof ex, ",\"network\":true,\"snapshot_chars\":%d,\"integrity_chars\":%d,\"integrity_bytes\":%d", (int)snap.size(), (int)it.size(), (int)((it.size() - pad) * 3 / 4));
  emit(rt.e, "att", "integrity_token", m, ok, ok ? "issued" : herr, ex);
  if (!ok) return false;
  STAGE(rt, "att", "minter", "att_minter(" + jstr(it) + ")");
  std::string all; size_t p = 0; int idx = 0;
  while (p <= binds.size()) {
    size_t q = binds.find(',', p); if (q == std::string::npos) q = binds.size();
    std::string b = binds.substr(p, q - p); p = q + 1;
    if (b.empty()) continue;
    STAGE(rt, "att", idx == 0 ? "mint_first" : "mint_warm", "att_mint(" + jstr(b) + ")");
    all += b + "=" + last + "\n"; idx++;
  }
  if (!tokenFile.empty()) host_write(tokenFile, all);
  std::string t; rt.e->eval("__touched()", "touched", t, rt.err);
  host_write(dir + "/touched.json", t);
  m.start(); rt.e->collectGarbage(); emit(rt.e, "att", "after_gc", m, true, t);
  m.start(); rt.destroy(); emit(nullptr, "att", "after_destroy", m, true, "");
  return true;
}

static bool scenarioCycle(const EngineOptions& opt, const std::string& pre, const std::string& dir, int n) {
  for (int i = 0; i < n; i++) {
    Runtime rt; Meter m; m.start(); std::string v;
    bool ok = rt.boot(opt, {"shim.js", "dom-data.js", "dom-ifaces.js", "dom.js", "vendor/ytsolver.js", "driver.js"});
    ok = ok && rt.run("yt_load(" + jstr(pre) + ")", v) && rt.run("yt_solve('n','rYKKd90cGmViBQaX')", v);
    ok = ok && rt.run("bg_load(" + jstr(dir + "/botguard-interpreter.js") + ")", v) && rt.run("bg_init(" + jstr(dir + "/botguard-challenge.json") + ")", v) && rt.run("bg_snapshot()", v);
    std::string err = rt.err;
    Engine* e = rt.e;
    char st[32]; snprintf(st, sizeof st, "iter_%03d_live", i);
    if (i == 0 || i == n - 1 || !ok) emit(e, "cycle", st, m, ok, ok ? "ok" : err);
    rt.destroy();
    snprintf(st, sizeof st, "iter_%03d_destroyed", i);
    if (i == 0 || i == n - 1 || (i + 1) % 10 == 0) emit(nullptr, "cycle", st, m, ok, "");
    if (!ok) return false;
  }
  return true;
}

static bool scenarioOverlap(const EngineOptions& opt, const std::string& pre, const std::string& dir, int n) {
  Runtime bg; Meter m; m.start(); std::string last;
  bool ok = bg.boot(opt, BG);
  emit(bg.e, "overlap", "bg_boot", m, ok, ok ? "" : bg.err);
  if (!ok || !bgStages(bg, "overlap", dir, false, "", nullptr)) return false;
  for (int i = 0; i < n; i++) {
    Runtime pl; m.start(); std::string v;
    ok = pl.boot(opt, PLAYER_COLD) && pl.run("yt_load(" + jstr(pre) + ")", v) && pl.run("yt_solve('n','rYKKd90cGmViBQaX')", v);
    char st[40]; snprintf(st, sizeof st, "player_%02d_live_with_bg", i);
    emit(pl.e, "overlap", st, m, ok, ok ? v : pl.err);
    pl.destroy();
    m.start(); ok = ok && bg.run("bg_snapshot()", v);   // persistent runtime still works
    snprintf(st, sizeof st, "bg_snapshot_after_%02d", i);
    emit(bg.e, "overlap", st, m, ok, ok ? "ok" : bg.err);
    if (!ok) return false;
  }
  bg.destroy(); m.start(); emit(nullptr, "overlap", "after_destroy", m, true, "");
  return true;
}

static bool scenarioRunaway(const EngineOptions& opt) {
  Runtime rt; Meter m; m.start();
  if (!rt.boot(opt, CORE)) { emit(rt.e, "runaway", "boot", m, false, rt.err); return false; }
  std::string v; m.start();
  bool ok = rt.run("(function(){ var i=0; while(true){ i++; } })()", v, 1500);
  bool interrupted = !ok;
  emit(rt.e, "runaway", "sync_loop_interrupted", m, interrupted, interrupted ? rt.err : "loop returned?!");
  m.start(); ok = rt.run("1+1", v);                    // runtime usable afterwards?
  emit(rt.e, "runaway", "usable_after_interrupt", m, ok && v == "2", ok ? v : rt.err);
  m.start(); ok = rt.run("new Promise(function(){})", v, 1000);  // unresolved async work
  emit(rt.e, "runaway", "unresolved_promise_times_out", m, !ok, rt.err);
  rt.destroy();
  return interrupted;
}

static bool scenarioOom(const EngineOptions& opt) {
  Runtime rt; Meter m; m.start();
  if (!rt.boot(opt, CORE)) { emit(rt.e, "oom", "boot", m, false, rt.err); return false; }
  std::string v; m.start();
  bool ok = rt.run("(function(){ var a=[]; try { for(;;) a.push(new Array(1000).join('x'+a.length)); } catch(e) { var n=a.length; a=null; return 'caught after '+n+': '+e; } })()", v, 60000);
  // Pass = the failure is reported (caught in JS or surfaced as an error to the host) without killing the process.
  emit(rt.e, "oom", "alloc_until_limit", m, true, ok ? v : "uncatchable in JS, surfaced to host: " + rt.err);
  m.start(); rt.e->collectGarbage(); bool ok2 = rt.run("1+1", v);
  emit(rt.e, "oom", "usable_after_oom", m, ok2 && v == "2", ok2 ? v : rt.err);
  rt.destroy();
  return ok2;
}

// ---- player cache with "last good version" fallback -------------------------------------------------------------
// What a client keeps between starts (report/notes-player-slicing.md, "Player cache"): one slim file per player
// version under <dir>/<id>.slim.js and <dir>/state.txt:
//   good <id> <sts>       versions whose slim file loaded and solved, newest first (at most CACHE_KEEP)
//   bad <id> <reason>     versions that could not be built, or that the host demoted (media server refused the answers)
// player-cache <dir> <id> [player.js] [challenges.json solutions.json] [--retry]
//   1. <id> known good and its slim file works             -> use it                      (source "cached")
//   2. else, <id> not known bad (or --retry), player given -> build, check, verify        (source "built")
//   3. else                                                -> newest other good version   (source "fallback")
//   The in_use stage says which version answers and which signature timestamp the host must send with it.
// player-cache-demote <dir> <id> [reason]   host feedback: this version's answers were refused
static const size_t CACHE_KEEP = 3;
struct CacheState {
  struct Good { std::string id, sts; }; struct Bad { std::string id, why; };
  std::vector<Good> good; std::vector<Bad> bad; std::string path;
  void load(const std::string& dir) {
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
static bool scenarioPlayerCache(const EngineOptions& opt, const std::string& dir, const std::string& id, const std::string& player, const std::string& chalIn, const std::string& solOut, bool retry, bool noStrict) {
  const char* SC = "player-cache";
  CacheState st; st.load(dir);
  Meter m; m.start();
  const std::string prefix = dir + "/" + id;
  const CacheState::Good* g = st.findGood(id); const CacheState::Bad* b = st.findBad(id);
  std::string source, why, sts = g ? g->sts : "";
  bool cur = false;
  if (b && !retry) why = "known bad: " + b->why;
  else if (g) {   // cached; a slim file that fails is rejected and, if the player file is at hand, rebuilt
    g_lastFail.clear(); cur = scenarioPlayerSlim(opt, player, prefix, true, 0, "", false, true); source = "cached";
    if (!cur) why = "cached slim file failed: " + g_lastFail;
  }
  if (!cur && !(b && !retry) && !player.empty() && (!g || why.size())) {
    std::string src;
    if (!host_read(player, src)) why = "cannot read " + player;
    else {
      sts = playerSts(src); src.clear(); src.shrink_to_fit();
      if (sts.empty()) why = "no signature timestamp in the player file";
      else { g_lastFail.clear(); cur = scenarioPlayerSlim(opt, player, prefix, false, 0, "", noStrict, true); source = "built"; if (!cur) why = "build failed: " + g_lastFail; else why.clear(); }
    }
  } else if (!cur && why.empty()) why = "not in the cache and no player file given";
  if (cur) st.markGood(id, sts); else if (!(b && !retry)) st.markBad(id, why);
  // fallback: newest other good version whose slim file still works
  std::string use = cur ? id : "";
  while (use.empty()) {
    const CacheState::Good* f = nullptr; for (const CacheState::Good& x : st.good) if (x.id != id) { f = &x; break; }
    if (!f) break;
    const std::string fid = f->id, fsts = f->sts;
    g_lastFail.clear();
    if (scenarioPlayerSlim(opt, "", dir + "/" + fid, true, 0, "", false, true)) { use = fid; sts = fsts; source = "fallback"; }
    else st.markBad(fid, "cached slim file failed: " + g_lastFail);
  }
  bool saved = st.save();
  if (use.empty()) { emit(nullptr, SC, "in_use", m, false, "no usable player version: " + id + " failed (" + why + ") and the cache holds no earlier good version"); return false; }
  std::string shortWhy = why.substr(0, 60); for (char& c : shortWhy) if ((unsigned char)c < 0x20 || c == '"') c = ' ';   // emit() cuts values at 160 bytes; this one must stay valid JSON (full reason: state.txt)
  emit(nullptr, SC, "in_use", m, saved, "{\"id\":" + jstr(use) + ",\"sts\":" + sts + ",\"source\":" + jstr(source) + ",\"wanted\":" + jstr(id) + ",\"reason\":" + jstr(cur ? "" : shortWhy) + "}");
  if (!saved) return false;
  g_failures = 0;   // a version that could not be built is an event here, not a failed run: the fallback answers
  // answer with the version in use
  Runtime rt; std::string last; m.start(); bool ok = rt.boot(opt, CORE);
  emit(rt.e, SC, "boot", m, ok, ok ? rt.e->version() : rt.err);
  if (!ok) return false;
  STAGE(rt, SC, "load", "yt_load_plain(" + jstr(dir + "/" + use + ".slim.js") + ")");
  if (!chalIn.empty()) STAGE(rt, SC, "solve_batch", "yt_solve_file(" + jstr(chalIn) + "," + jstr(solOut) + ")");
  else { STAGE(rt, SC, "n", "yt_solve('n','rYKKd90cGmViBQaX')"); STAGE(rt, SC, "sig", std::string(HEX) + "(yt_solve('sig'," + SIG_IN_EXPR + "))"); }
  m.start(); rt.destroy(); emit(nullptr, SC, "after_destroy", m, true, "");
  return true;
}
static bool scenarioPlayerCacheDemote(const std::string& dir, const std::string& id, const std::string& reason) {
  CacheState st; st.load(dir); Meter m; m.start();
  const bool was = st.findGood(id) != nullptr;
  st.markBad(id, "reported by the host: " + (reason.empty() ? std::string("answers refused") : reason));
  bool ok = st.save();
  emit(nullptr, "player-cache-demote", "demote", m, ok, id + (was ? " was good" : " was not listed as good") + "; next good: " + (st.good.empty() ? std::string("none") : st.good[0].id));
  return ok;
}

int main(int argc, char** argv) {
  std::vector<std::string> a;
  EngineOptions opt;
  bool live = false, noStrict = false, retry = false; int dropBodies = 0; std::string binds = "dQw4w9WgXcQ,jNQXAC9IVRw", pre, tokenFile;
  for (int i = 1; i < argc; i++) {
    std::string s = argv[i];
    if (s == "--heap-mb" && i + 1 < argc) opt.heapLimitBytes = (size_t)atoi(argv[++i]) * 1024 * 1024;
    else if (s == "--stack-kb" && i + 1 < argc) opt.stackLimitBytes = (size_t)atoi(argv[++i]) * 1024;
    else if (s == "--json" && i + 1 < argc) g_json = fopen(argv[++i], "a");
    else if (s == "--label" && i + 1 < argc) g_label = argv[++i];
    else if (s == "--root" && i + 1 < argc) g_root = argv[++i];
    else if (s == "--pre" && i + 1 < argc) pre = argv[++i];
    else if (s == "--bind" && i + 1 < argc) binds = argv[++i];
    else if (s == "--tokens" && i + 1 < argc) tokenFile = argv[++i];
    else if (s == "--live") live = true;
    else if (s == "--drop" && i + 1 < argc) dropBodies = atoi(argv[++i]);
    else if (s == "--retry") retry = true;           // player-cache: try a version again that is marked bad
    else if (s == "--no-strict") noStrict = true;   // test hook: entry detection by the loose rules + behaviour check only
    else a.push_back(s);
  }
  if (a.empty()) { fprintf(stderr, "usage: see harness/native/main.cpp\n"); return 2; }
  plat_init();
  bool ok = false;
  const std::string& sc = a[0];
  g_scenario = a[0].c_str();
  if (sc == "info") {
    Meter m0; m0.start(); emit(nullptr, "info", "process_start", m0, true, "");
    Runtime rt; Meter m; m.start(); ok = rt.boot(opt, {});
    emit(rt.e, "info", "engine_init", m, ok, ok ? rt.e->version() : rt.err);
    rt.destroy();
    if (ok) { m.start(); ok = rt.boot(opt, CORE); emit(rt.e, "info", "second_runtime_with_shim", m, ok, ok ? "" : rt.err); }
  } else if (sc == "player" && a.size() > 1) ok = scenarioPlayer(opt, a[1], pre.empty() ? "build/work/pre-" + std::string(createEngine()->name()) + ".js" : pre);
  else if (sc == "player-cached" && a.size() > 1) ok = scenarioPlayerCached(opt, a[1]);
  else if (sc == "player-slim" && a.size() > 1) ok = scenarioPlayerSlim(opt, a[1], pre.empty() ? "build/work/native-slices/player" : pre, false, dropBodies, "", noStrict);
  else if (sc == "player-slim-cached" && a.size() > 1) ok = scenarioPlayerSlim(opt, a.size() > 2 ? a[2] : "", a[1], true);
  else if (sc == "player-cache" && a.size() > 2) ok = scenarioPlayerCache(opt, a[1], a[2], a.size() > 3 ? a[3] : "", a.size() > 5 ? a[4] : "", a.size() > 5 ? a[5] : "", retry, noStrict);
  else if (sc == "player-cache-demote" && a.size() > 2) ok = scenarioPlayerCacheDemote(a[1], a[2], a.size() > 3 ? a[3] : "");
  else if (sc == "solve" && a.size() > 3) ok = scenarioSolve(opt, a[1], pre.empty() ? a[1] + ".pre.js" : pre, a[1] == "-", a[2], a[3]);
  else if (sc == "player-bc" && a.size() > 2) ok = scenarioPlayerBc(opt, a[1], a[2]);
  else if (sc == "bg" && a.size() > 1) ok = scenarioBg(opt, a[1], live, binds, tokenFile);
  else if (sc == "att" && a.size() > 1) ok = scenarioAtt(opt, a[1], binds, tokenFile);
  else if (sc == "cycle" && a.size() > 3) ok = scenarioCycle(opt, a[1], a[2], atoi(a[3].c_str()));
  else if (sc == "overlap" && a.size() > 3) ok = scenarioOverlap(opt, a[1], a[2], atoi(a[3].c_str()));
  else if (sc == "js" && a.size() > 1) {   // debug: boot everything, run a JS file as one task, print result
    Runtime rt; Meter m; m.start(); std::string src, v;
    ok = rt.boot(opt, getenv("BT_NODOM") ? PLAYER_COLD : std::vector<std::string>{"shim.js", "dom-data.js", "dom-ifaces.js", "dom.js", "vendor/ytsolver.js", "driver.js"}) && host_read(a[1], src) && rt.run("(function(){" + src + "})()", v, 600000);
    emit(rt.e, "js", a[1], m, ok, ok ? v : rt.err);
    puts(ok ? v.c_str() : rt.err.c_str());
  }
  else if (sc == "runaway") ok = scenarioRunaway(opt);
  else if (sc == "oom") ok = scenarioOom(opt);
  else { fprintf(stderr, "unknown scenario\n"); return 2; }
  if (g_json) fclose(g_json);
  if (!ok || g_failures) { for (size_t i = 0; i < g_logs.size() && i < 20; i++) fprintf(stderr, "log: %s\n", g_logs[i].c_str()); }
  return ok && !g_failures ? 0 : 1;
}
