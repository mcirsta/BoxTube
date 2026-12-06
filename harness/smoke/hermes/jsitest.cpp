// Hermes JSI embedding proof for BoxTube. One subcommand per experiment so that
// a fatal abort in one experiment cannot hide the results of the others.
//   jsitest eval <file.js>          evaluate source from disk, host fns, drain microtasks
//   jsitest idle                    idle runtime memory
//   jsitest heap                    heap statistics
//   jsitest oom <maxHeapMB> <js|arraybuffer|string>
//   jsitest stack                   JS + native-reentrant stack overflow
//   jsitest interrupt               watchTimeLimit + asyncTriggerTimeout on while(true){}
//   jsitest bytecode <file.js> <out.hbc>   compile to .hbc, reload, timings
//   jsitest churn [n]               create/destroy runtime n times, memory before/after
#include <hermes/hermes.h>
#include <hermes/CompileJS.h>
#include <hermes/Public/JSOutOfMemoryError.h>
#include <jsi/jsi.h>
#include <jsi/instrumentation.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <typeinfo>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

namespace jsi = facebook::jsi;
namespace fh = facebook::hermes;
using Clock = std::chrono::steady_clock;

static double msSince(Clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

struct Mem {
  size_t workingSet = 0, privateBytes = 0;
};
static Mem mem() {
  Mem m;
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS_EX pmc;
  if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc))) {
    m.workingSet = pmc.WorkingSetSize;
    m.privateBytes = pmc.PrivateUsage;
  }
#endif
  return m;
}
static void printMem(const char *label) {
  Mem m = mem();
  printf("[mem] %-28s workingSet=%8.2f MB  privateBytes=%8.2f MB\n", label,
         m.workingSet / 1048576.0, m.privateBytes / 1048576.0);
  fflush(stdout);
}

static bool readFile(const std::string &path, std::string &out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

class StringBuf : public jsi::Buffer {
 public:
  explicit StringBuf(std::string s) : s_(std::move(s)) {}
  size_t size() const override { return s_.size(); }
  const uint8_t *data() const override { return (const uint8_t *)s_.data(); }
 private:
  std::string s_;
};

static void installHostFunctions(jsi::Runtime &rt) {
  auto printFn = jsi::Function::createFromHostFunction(
      rt, jsi::PropNameID::forAscii(rt, "print"), 1,
      [](jsi::Runtime &rt, const jsi::Value &, const jsi::Value *args, size_t count) -> jsi::Value {
        std::string line;
        for (size_t i = 0; i < count; ++i) {
          if (i) line += ' ';
          line += args[i].toString(rt).utf8(rt);
        }
        printf("%s\n", line.c_str());
        fflush(stdout);
        return jsi::Value::undefined();
      });
  rt.global().setProperty(rt, "print", printFn);
  auto addFn = jsi::Function::createFromHostFunction(
      rt, jsi::PropNameID::forAscii(rt, "nativeAdd"), 2,
      [](jsi::Runtime &rt, const jsi::Value &, const jsi::Value *args, size_t count) -> jsi::Value {
        if (count < 2 || !args[0].isNumber() || !args[1].isNumber())
          throw jsi::JSError(rt, "nativeAdd expects two numbers");
        return jsi::Value(args[0].asNumber() + args[1].asNumber());
      });
  rt.global().setProperty(rt, "nativeAdd", addFn);
}

/// Run \p fn and describe which exception type (if any) escaped.
template <typename F>
static std::string guarded(jsi::Runtime *rt, F fn) {
  try {
    fn();
    return "OK(no exception)";
  } catch (const jsi::JSError &e) {
    return std::string("jsi::JSError: ") + e.getMessage();
  } catch (const ::hermes::vm::JSOutOfMemoryError &e) {
    std::string w = e.what();
    return "hermes::vm::JSOutOfMemoryError: " + w.substr(0, w.find('\n'));
  } catch (const jsi::JSINativeException &e) {
    return std::string("jsi::JSINativeException: ") + e.what();
  } catch (const std::exception &e) {
    return std::string("std::exception(") + typeid(e).name() + "): " + e.what();
  } catch (...) {
    return "unknown C++ exception";
  }
}

static void fatalHandler(const std::string &msg) {
  printf("[fatal-handler] hermes fatal: %s\n", msg.c_str());
  fflush(stdout);
  // Returning lets Hermes abort; a host could longjmp/exit(…) here instead.
}
static void installFatalHandler() {
  auto *root = jsi::castInterface<fh::IHermesRootAPI>(fh::makeHermesRootAPI());
  root->setFatalHandler(fatalHandler);
}

static int cmdEval(const std::string &path) {
  std::string src;
  if (!readFile(path, src)) { printf("cannot read %s\n", path.c_str()); return 2; }
  auto rt = fh::makeHermesRuntime();
  installHostFunctions(*rt);
  printf("[eval] nativeAdd from JS: %s\n",
         rt->evaluateJavaScript(std::make_shared<StringBuf>("String(nativeAdd(40, 2))"), "inline").getString(*rt).utf8(*rt).c_str());
  printf("[eval] host fn throwing -> %s\n",
         guarded(rt.get(), [&] { rt->evaluateJavaScript(std::make_shared<StringBuf>("nativeAdd('x')"), "inline"); }).c_str());
  auto t0 = Clock::now();
  std::string r = guarded(rt.get(), [&] { rt->evaluateJavaScript(std::make_shared<StringBuf>(src), path); });
  printf("[eval] evaluateJavaScript(%s) -> %s in %.1f ms\n", path.c_str(), r.c_str(), msSince(t0));
  bool drained = rt->drainMicrotasks();
  printf("[eval] drainMicrotasks() -> %s\n", drained ? "true (queue empty)" : "false");
  if (rt->global().hasProperty(*rt, "__finish")) {
    jsi::Value f = rt->global().getProperty(*rt, "__finish");
    if (f.isObject() && f.getObject(*rt).isFunction(*rt)) {
      printf("[eval] calling __finish() after drain: %s\n",
             guarded(rt.get(), [&] { f.getObject(*rt).getFunction(*rt).call(*rt); }).c_str());
    }
  }
  return 0;
}

static void dumpHeap(jsi::Runtime &rt, const char *label) {
  auto info = rt.instrumentation().getHeapInfo(true);
  std::map<std::string, int64_t> sorted(info.begin(), info.end());
  printf("[heap] %s\n", label);
  for (auto &kv : sorted) printf("    %-40s %lld\n", kv.first.c_str(), (long long)kv.second);
  fflush(stdout);
}

static int cmdIdle() {
  printMem("process start");
  auto rt = fh::makeHermesRuntime();
  printMem("1 runtime created (default)");
  rt->evaluateJavaScript(std::make_shared<StringBuf>("1+1"), "x");
  printMem("after trivial eval (compiler used)");
  {
    auto cfg = ::hermes::vm::RuntimeConfig::Builder()
                   .withGCConfig(::hermes::vm::GCConfig::Builder().withInitHeapSize(1 << 20).withMaxHeapSize(64 << 20).build())
                   .build();
    auto rt2 = fh::makeHermesRuntime(cfg);
    printMem("2nd runtime (init 1MB, max 64MB)");
  }
  printMem("2nd runtime destroyed");
  rt.reset();
  printMem("all runtimes destroyed");
  return 0;
}

static int cmdHeap() {
  auto rt = fh::makeHermesRuntime();
  installHostFunctions(*rt);
  dumpHeap(*rt, "fresh runtime");
  rt->evaluateJavaScript(std::make_shared<StringBuf>(
      "globalThis.keep=[]; for (var i=0;i<200000;i++) keep.push({i:i, s:'str'+i});"), "alloc");
  dumpHeap(*rt, "after allocating 200k objects");
  rt->evaluateJavaScript(std::make_shared<StringBuf>("keep=null;"), "free");
  rt->instrumentation().collectGarbage("test");
  dumpHeap(*rt, "after dropping them + collectGarbage()");
  printf("[heap] HermesInternal.getInstrumentedStats / getRuntimeProperties from JS:\n");
  rt->evaluateJavaScript(std::make_shared<StringBuf>(
      "print(typeof HermesInternal, typeof HermesInternal==='object' ? JSON.stringify(HermesInternal.getRuntimeProperties()) : '');"), "hi");
  return 0;
}

static int cmdOom(int maxMB, const std::string &kind) {
  installFatalHandler();
  auto cfg = ::hermes::vm::RuntimeConfig::Builder()
                 .withGCConfig(::hermes::vm::GCConfig::Builder()
                                   .withInitHeapSize(4 << 20)
                                   .withMaxHeapSize((uint32_t)maxMB << 20)
                                   .build())
                 .build();
  auto rt = fh::makeHermesRuntime(cfg);
  installHostFunctions(*rt);
  printMem("before oom script");
  const char *js =
      kind == "arraybuffer"
          ? "var keep=[]; var n=0; try { for(;;){ keep.push(new ArrayBuffer(8<<20)); n++; if (n>=400) break; } print('allocated '+n+' x 8MB ArrayBuffers without error'); } catch(e) { print('JS caught after '+n+' buffers: '+e.name+': '+e.message); }"
      : kind == "string"
          ? "var s='x'; var n=0; try { for(;;){ s=s+s; n++; } } catch(e) { print('JS caught after '+n+' doublings (len '+s.length+'): '+e.name+': '+e.message); }"
          : "var keep=[]; var n=0; try { for(;;){ keep.push({a:n, b:[n,n,n], c:'s'+n}); n++; } } catch(e) { print('JS caught after '+n+' objects: '+e.name+': '+e.message); }";
  auto t0 = Clock::now();
  std::string r = guarded(rt.get(), [&] { rt->evaluateJavaScript(std::make_shared<StringBuf>(js), "oom.js"); });
  printf("[oom] kind=%s maxHeap=%dMB -> C++ saw: %s (%.0f ms)\n", kind.c_str(), maxMB, r.c_str(), msSince(t0));
  printMem("after oom script");
  // Is the runtime still usable?
  std::string again = guarded(rt.get(), [&] {
    jsi::Value v = rt->evaluateJavaScript(std::make_shared<StringBuf>("keep=null; s=null; 6*7"), "after.js");
    printf("[oom] same runtime afterwards evaluates 6*7 = %g\n", v.asNumber());
  });
  printf("[oom] reuse of same runtime: %s\n", again.c_str());
  std::string destroy = guarded(nullptr, [&] { rt.reset(); });
  printf("[oom] destroy runtime: %s\n", destroy.c_str());
  printMem("after destroying runtime");
  std::string fresh = guarded(nullptr, [&] {
    auto rt2 = fh::makeHermesRuntime(cfg);
    printf("[oom] fresh runtime evaluates 1+1 = %g\n",
           rt2->evaluateJavaScript(std::make_shared<StringBuf>("1+1"), "fresh.js").asNumber());
  });
  printf("[oom] fresh runtime after OOM: %s\n", fresh.c_str());
  return 0;
}

static int cmdStack() {
  installFatalHandler();
  auto rt = fh::makeHermesRuntime();
  installHostFunctions(*rt);
  // 1. Pure JS recursion, uncaught in JS -> what reaches C++?
  printf("[stack] uncaught JS recursion -> %s\n",
         guarded(rt.get(), [&] { rt->evaluateJavaScript(std::make_shared<StringBuf>("function r(){ return r()+1 } r()"), "rec.js"); }).c_str());
  // 2. Caught in JS, report depth.
  printf("[stack] caught in JS -> %s\n",
         guarded(rt.get(), [&] {
           auto v = rt->evaluateJavaScript(std::make_shared<StringBuf>(
               "var d=0; function r2(){ d++; r2() } var m; try { r2() } catch(e) { m = e.name+': '+e.message } m + ' at depth ' + d"), "rec2.js");
           printf("        %s\n", v.getString(*rt).utf8(*rt).c_str());
         }).c_str());
  // 3. Recursion that re-enters native code on every level (JS -> host fn -> JS ...).
  auto reenter = jsi::Function::createFromHostFunction(
      *rt, jsi::PropNameID::forAscii(*rt, "reenter"), 1,
      [](jsi::Runtime &rt, const jsi::Value &, const jsi::Value *args, size_t) -> jsi::Value {
        return args[0].getObject(rt).getFunction(rt).call(rt);
      });
  rt->global().setProperty(*rt, "reenter", reenter);
  printf("[stack] JS<->native re-entrant recursion -> %s\n",
         guarded(rt.get(), [&] {
           auto v = rt->evaluateJavaScript(std::make_shared<StringBuf>(
               "var nd=0; function nr(){ nd++; return reenter(nr) } var nm; try { nr() } catch(e) { nm = e.name+': '+e.message } nm + ' at depth ' + nd"), "rec3.js");
           printf("        %s\n", v.getString(*rt).utf8(*rt).c_str());
         }).c_str());
  // 4. Deeply nested source (parser/compiler recursion).
  printf("[stack] deeply nested source (100000 parens) -> %s\n",
         guarded(rt.get(), [&] {
           std::string s(100000, '(');
           s += "1";
           s += std::string(100000, ')');
           rt->evaluateJavaScript(std::make_shared<StringBuf>(s), "deep.js");
         }).c_str());
  printf("[stack] runtime still usable -> %s\n",
         guarded(rt.get(), [&] {
           printf("        2+2 = %g\n", rt->evaluateJavaScript(std::make_shared<StringBuf>("2+2"), "ok.js").asNumber());
         }).c_str());
  return 0;
}

static int cmdInterrupt() {
  auto rt = fh::makeHermesRuntime(); // AsyncBreakCheckInEval defaults to true
  installHostFunctions(*rt);
  // A. Time limit monitor.
  rt->watchTimeLimit(300);
  auto t0 = Clock::now();
  std::string r = guarded(rt.get(), [&] { rt->evaluateJavaScript(std::make_shared<StringBuf>("while(true){}"), "loop.js"); });
  printf("[interrupt] watchTimeLimit(300) on while(true){} -> %s after %.0f ms\n", r.c_str(), msSince(t0));
  rt->unwatchTimeLimit();
  // B. Is the timeout catchable by JS try/catch?
  rt->watchTimeLimit(300);
  t0 = Clock::now();
  r = guarded(rt.get(), [&] {
    auto v = rt->evaluateJavaScript(std::make_shared<StringBuf>(
        "var c='not caught'; try { while(true){} } catch(e) { c = 'JS caught: '+e } c"), "loop2.js");
    printf("        script returned: %s\n", v.toString(*rt).utf8(*rt).c_str());
  });
  printf("[interrupt] try{while(true){}}catch -> %s after %.0f ms\n", r.c_str(), msSince(t0));
  rt->unwatchTimeLimit();
  // C. asyncTriggerTimeout from another thread.
  std::thread killer([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    rt->asyncTriggerTimeout();
  });
  t0 = Clock::now();
  r = guarded(rt.get(), [&] { rt->evaluateJavaScript(std::make_shared<StringBuf>("for(;;){ Math.sqrt(2) }"), "loop3.js"); });
  killer.join();
  printf("[interrupt] asyncTriggerTimeout() from 2nd thread -> %s after %.0f ms\n", r.c_str(), msSince(t0));
  // D. Loop inside code created by eval / new Function.
  rt->watchTimeLimit(300);
  t0 = Clock::now();
  r = guarded(rt.get(), [&] { rt->evaluateJavaScript(std::make_shared<StringBuf>("new Function('while(true){}')()"), "loop4.js"); });
  printf("[interrupt] loop inside new Function -> %s after %.0f ms\n", r.c_str(), msSince(t0));
  rt->unwatchTimeLimit();
  // E. Runtime usable afterwards?
  r = guarded(rt.get(), [&] {
    printf("        3*3 = %g\n", rt->evaluateJavaScript(std::make_shared<StringBuf>("3*3"), "ok.js").asNumber());
  });
  printf("[interrupt] runtime usable afterwards -> %s\n", r.c_str());
  return 0;
}

static int cmdBytecode(const std::string &path, const std::string &hbcPath) {
  std::string src;
  if (!readFile(path, src)) { printf("cannot read %s\n", path.c_str()); return 2; }
  printf("[bytecode] source %s: %.2f MB\n", path.c_str(), src.size() / 1048576.0);
  auto *root = jsi::castInterface<fh::IHermesRootAPI>(fh::makeHermesRootAPI());
  printf("[bytecode] bytecode version %u\n", root->getBytecodeVersion());

  // 1. Source -> evaluate (default SmartCompilation: lazy for big files).
  for (int pass = 0; pass < 2; ++pass) {
    auto rt = fh::makeHermesRuntime();
    installHostFunctions(*rt);
    Mem m0 = mem();
    auto t0 = Clock::now();
    auto prepared = rt->prepareJavaScript(std::make_shared<StringBuf>(src), path);
    double tPrep = msSince(t0);
    t0 = Clock::now();
    std::string r = guarded(rt.get(), [&] { rt->evaluatePreparedJavaScript(prepared); });
    double tRun = msSince(t0);
    Mem m1 = mem();
    printf("[bytecode] SOURCE  (default/lazy) pass %d: prepare %.1f ms, run %.1f ms, +private %.2f MB -> %s\n",
           pass, tPrep, tRun, ((double)m1.privateBytes - (double)m0.privateBytes) / 1048576.0, r.c_str());
  }
  // 1b. Source, forced eager compilation.
  {
    auto cfg = ::hermes::vm::RuntimeConfig::Builder().withCompilationMode(::hermes::vm::ForceEagerCompilation).build();
    auto rt = fh::makeHermesRuntime(cfg);
    installHostFunctions(*rt);
    Mem m0 = mem();
    auto t0 = Clock::now();
    auto prepared = rt->prepareJavaScript(std::make_shared<StringBuf>(src), path);
    double tPrep = msSince(t0);
    t0 = Clock::now();
    std::string r = guarded(rt.get(), [&] { rt->evaluatePreparedJavaScript(prepared); });
    double tRun = msSince(t0);
    Mem m1 = mem();
    printf("[bytecode] SOURCE  (ForceEagerCompilation): prepare %.1f ms, run %.1f ms, +private %.2f MB -> %s\n",
           tPrep, tRun, ((double)m1.privateBytes - (double)m0.privateBytes) / 1048576.0, r.c_str());
  }
  // 2. Compile to HBC with the in-process compiler (hermes::compileJS).
  for (int opt = 0; opt < 2; ++opt) {
    std::string bc;
    auto t0 = Clock::now();
    bool ok = ::hermes::compileJS(src, path, bc, /*optimize*/ opt == 1, /*emitAsyncBreakCheck*/ true, nullptr);
    double tComp = msSince(t0);
    printf("[bytecode] compileJS(optimize=%d, asyncBreakCheck=1) -> %s, %.2f MB hbc in %.1f ms\n", opt,
           ok ? "ok" : "FAILED", bc.size() / 1048576.0, tComp);
    if (!ok) continue;
    std::string outPath = hbcPath + (opt ? ".O.hbc" : ".O0.hbc");
    { std::ofstream o(outPath, std::ios::binary); o.write(bc.data(), (std::streamsize)bc.size()); }
    // 3. Load it back from disk.
    for (int pass = 0; pass < 2; ++pass) {
      std::string disk;
      auto tr = Clock::now();
      readFile(outPath, disk);
      double tRead = msSince(tr);
      bool isBc = root->isHermesBytecode((const uint8_t *)disk.data(), disk.size());
      auto rt = fh::makeHermesRuntime();
      installHostFunctions(*rt);
      Mem m0 = mem();
      auto t1 = Clock::now();
      auto prepared = rt->prepareJavaScript(std::make_shared<StringBuf>(std::move(disk)), path);
      double tPrep = msSince(t1);
      t1 = Clock::now();
      std::string r = guarded(rt.get(), [&] { rt->evaluatePreparedJavaScript(prepared); });
      double tRun = msSince(t1);
      Mem m1 = mem();
      printf("[bytecode] HBC(opt=%d) pass %d: isHermesBytecode=%d read %.1f ms, prepare %.1f ms, run %.1f ms, +private %.2f MB -> %s\n",
             opt, pass, isBc, tRead, tPrep, tRun, ((double)m1.privateBytes - (double)m0.privateBytes) / 1048576.0, r.c_str());
    }
  }
  return 0;
}

static int cmdChurn(int n) {
  const char *js = "var a=[]; for (var i=0;i<20000;i++) a.push({i:i, s:'v'+i}); Promise.resolve(1).then(function(v){ globalThis.done=v }); a.length";
  // Warm up once so one-time process allocations are excluded.
  { auto rt = fh::makeHermesRuntime(); rt->evaluateJavaScript(std::make_shared<StringBuf>(js), "churn.js"); rt->drainMicrotasks(); }
  Mem before = mem();
  printMem("before churn (after 1 warm-up)");
  auto t0 = Clock::now();
  for (int i = 0; i < n; ++i) {
    auto rt = fh::makeHermesRuntime();
    installHostFunctions(*rt);
    rt->evaluateJavaScript(std::make_shared<StringBuf>(js), "churn.js");
    rt->drainMicrotasks();
    if (i == n / 2) printMem("mid churn (runtime alive)");
  }
  double total = msSince(t0);
  Mem after = mem();
  printMem("after churn");
  printf("[churn] %d create/eval/destroy cycles in %.0f ms (%.2f ms each); delta workingSet=%+.2f MB privateBytes=%+.2f MB\n",
         n, total, total / n, ((double)after.workingSet - (double)before.workingSet) / 1048576.0,
         ((double)after.privateBytes - (double)before.privateBytes) / 1048576.0);
  // Bare create/destroy timing.
  t0 = Clock::now();
  for (int i = 0; i < n; ++i) { auto rt = fh::makeHermesRuntime(); }
  printf("[churn] bare makeHermesRuntime()+destroy: %.2f ms each\n", msSince(t0) / n);
  printMem("after bare churn");
  return 0;
}

int main(int argc, char **argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  std::string cmd = argc > 1 ? argv[1] : "";
  printf("[jsitest] %s, sizeof(void*)=%d\n", cmd.c_str(), (int)sizeof(void *));
  try {
    if (cmd == "eval" && argc > 2) return cmdEval(argv[2]);
    if (cmd == "idle") return cmdIdle();
    if (cmd == "heap") return cmdHeap();
    if (cmd == "oom" && argc > 3) return cmdOom(atoi(argv[2]), argv[3]);
    if (cmd == "stack") return cmdStack();
    if (cmd == "interrupt") return cmdInterrupt();
    if (cmd == "bytecode" && argc > 3) return cmdBytecode(argv[2], argv[3]);
    if (cmd == "churn") return cmdChurn(argc > 2 ? atoi(argv[2]) : 100);
  } catch (const std::exception &e) {
    printf("[jsitest] escaped exception %s: %s\n", typeid(e).name(), e.what());
    return 3;
  }
  printf("usage: see top of jsitest.cpp\n");
  return 1;
}
