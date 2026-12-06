// Hermes (Static Hermes / V1) adapter via JSI. Downloaded scripts are compiled at runtime by the
// in-process compiler; nothing here is AOT-compiled.
#include <hermes/hermes.h>
#include <hermes/CompileJS.h>
#include <jsi/jsi.h>
#include <jsi/instrumentation.h>
#include "engine.h"
#include <memory>

namespace jsi = facebook::jsi;
namespace fh = facebook::hermes;

namespace {
class StrBuf : public jsi::Buffer {
  std::string s;
 public:
  explicit StrBuf(std::string v) : s(std::move(v)) {}
  size_t size() const override { return s.size(); }
  const uint8_t* data() const override { return (const uint8_t*)s.data(); }
};
}  // namespace

class HermesEngine : public Engine {
  std::unique_ptr<fh::HermesRuntime> rt;
  void addFn(const char* name, unsigned argc, jsi::HostFunctionType fn) {
    rt->global().setProperty(*rt, name, jsi::Function::createFromHostFunction(*rt, jsi::PropNameID::forAscii(*rt, name), argc, std::move(fn)));
  }
  template <class F> bool guarded(F f, std::string& out, std::string& err) {
    try { jsi::Value v = f(); out = v.toString(*rt).utf8(*rt); return true; }
    catch (const jsi::JSError& e) { err = e.getMessage() + "\n" + e.getStack(); }
    catch (const jsi::JSIException& e) { err = std::string("JSIException: ") + e.what(); }
    catch (const std::exception& e) { err = std::string("native exception: ") + e.what(); }
    return false;
  }
 public:
  const char* name() override { return "hermes"; }
  std::string version() override { return "hermes static_h (see report/notes-hermes.md for commit)"; }
  bool init(const EngineOptions& opt, std::string& err) override {
    auto gc = ::hermes::vm::GCConfig::Builder().withInitHeapSize(1 << 20);
    if (opt.heapLimitBytes) gc.withMaxHeapSize((uint32_t)opt.heapLimitBytes);
    auto cfg = ::hermes::vm::RuntimeConfig::Builder().withGCConfig(gc.build()).withMicrotaskQueue(true).withEnableEval(true).withAsyncBreakCheckInEval(true);
    rt = fh::makeHermesRuntime(cfg.build());
    addFn("__host_log", 1, [](jsi::Runtime& r, const jsi::Value&, const jsi::Value* a, size_t n) { if (n) host_log(a[0].toString(r).utf8(r)); return jsi::Value::undefined(); });
    addFn("__host_now", 0, [](jsi::Runtime&, const jsi::Value&, const jsi::Value*, size_t) { return jsi::Value(host_now()); });
    addFn("__host_random", 0, [](jsi::Runtime&, const jsi::Value&, const jsi::Value*, size_t) { return jsi::Value(host_random()); });
    addFn("__host_read", 1, [](jsi::Runtime& r, const jsi::Value&, const jsi::Value* a, size_t n) -> jsi::Value {
      std::string p = n ? a[0].toString(r).utf8(r) : "", out;
      if (!host_read(p, out)) throw jsi::JSError(r, "cannot read " + p);
      return jsi::String::createFromUtf8(r, out);
    });
    addFn("__host_write", 2, [](jsi::Runtime& r, const jsi::Value&, const jsi::Value* a, size_t n) -> jsi::Value {
      if (n < 2) return jsi::Value(false);
      return jsi::Value(host_write(a[0].toString(r).utf8(r), a[1].toString(r).utf8(r)));
    });
    // No __host_new_realm: a Hermes runtime has exactly one global object.
    return true;
  }
  bool eval(const std::string& src, const std::string& name, std::string& out, std::string& err) override {
    return guarded([&] { return rt->evaluateJavaScript(std::make_shared<StrBuf>(src), name); }, out, err);
  }
  void pumpJobs() override {
    try { rt->drainMicrotasks(); } catch (const std::exception& e) { host_log(std::string("[job exception] ") + e.what()); }
  }
  void requestInterrupt() override { rt->asyncTriggerTimeout(); }
  bool supportsInterrupt() override { return true; }
  void clearInterrupt() override {}
  HeapStats heapStats() override {
    HeapStats h;
    try {
      auto info = rt->instrumentation().getHeapInfo(false);
      auto a = info.find("hermes_allocatedBytes"); if (a != info.end()) h.used = a->second;
      auto c = info.find("hermes_heapSize"); if (c != info.end()) h.capacity = c->second;
    } catch (...) {}
    return h;
  }
  void collectGarbage() override { rt->instrumentation().collectGarbage("harness"); }
  bool compileToCache(const std::string& src, const std::string& name, std::string& blob, std::string& err) override {
    if (!::hermes::compileJS(src, name, blob, true, true, nullptr)) { err = "compileJS failed"; return false; }
    return true;
  }
  bool evalCache(const std::string& blob, const std::string& name, std::string& out, std::string& err) override {
    return guarded([&] { return rt->evaluateJavaScript(std::make_shared<StrBuf>(blob), name); }, out, err);
  }
};
Engine* createEngine() { return new HermesEngine(); }
