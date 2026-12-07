// JavaScriptCore adapter (JSCOnly port, public C API plus two private headers for time limit and heap statistics).
#include <JavaScriptCore/JavaScript.h>
#include <JavaScriptCore/JSContextRefPrivate.h>
#include <JavaScriptCore/JSBasePrivate.h>
#include "engine.h"
#include <atomic>
#include <vector>

extern "C" JS_EXPORT void JSSynchronousGarbageCollectForDebugging(JSContextRef ctx);

namespace {
std::string toStd(JSStringRef s) {
  size_t n = JSStringGetMaximumUTF8CStringSize(s); std::string out(n, '\0');
  size_t w = JSStringGetUTF8CString(s, &out[0], n); out.resize(w ? w - 1 : 0); return out;
}
std::string valueToStd(JSContextRef c, JSValueRef v) {
  JSValueRef exc = nullptr; JSStringRef s = JSValueToStringCopy(c, v, &exc);
  if (!s) return "<unprintable>";
  std::string r = toStd(s); JSStringRelease(s); return r;
}
JSValueRef mkStr(JSContextRef c, const std::string& s) {
  // Explicit UTF-8 -> UTF-16 conversion is done by JSC for a NUL-terminated C string; sources contain no NULs.
  JSStringRef js = JSStringCreateWithUTF8CString(s.c_str()); JSValueRef v = JSValueMakeString(c, js); JSStringRelease(js); return v;
}
JSValueRef fnLog(JSContextRef c, JSObjectRef, JSObjectRef, size_t n, const JSValueRef a[], JSValueRef*) { if (n) host_log(valueToStd(c, a[0])); return JSValueMakeUndefined(c); }
JSValueRef fnNow(JSContextRef c, JSObjectRef, JSObjectRef, size_t, const JSValueRef[], JSValueRef*) { return JSValueMakeNumber(c, host_now()); }
JSValueRef fnRandom(JSContextRef c, JSObjectRef, JSObjectRef, size_t, const JSValueRef[], JSValueRef*) { return JSValueMakeNumber(c, host_random()); }
JSValueRef fnRead(JSContextRef c, JSObjectRef, JSObjectRef, size_t n, const JSValueRef a[], JSValueRef* exc) {
  std::string p = n ? valueToStd(c, a[0]) : "", out;
  if (!host_read(p, out)) { *exc = mkStr(c, "cannot read " + p); return JSValueMakeUndefined(c); }
  return mkStr(c, out);
}
JSValueRef fnWrite(JSContextRef c, JSObjectRef, JSObjectRef, size_t n, const JSValueRef a[], JSValueRef*) {
  if (n < 2) return JSValueMakeBoolean(c, false);
  return JSValueMakeBoolean(c, host_write(valueToStd(c, a[0]), valueToStd(c, a[1])));
}
std::vector<JSGlobalContextRef>* g_realms;
JSValueRef fnNewRealm(JSContextRef c, JSObjectRef, JSObjectRef, size_t, const JSValueRef[], JSValueRef*) {
  JSGlobalContextRef n = JSGlobalContextCreateInGroup(JSContextGetGroup(c), nullptr);
  g_realms->push_back(n);
  return JSContextGetGlobalObject(n);
}
}  // namespace

class JSCEngine : public Engine {
  JSContextGroupRef group = nullptr; JSGlobalContextRef ctx = nullptr;
  std::vector<JSGlobalContextRef> realms;
  std::atomic<bool> interrupt{false};
  static bool shouldTerminate(JSContextRef, void* self) {
    JSCEngine* e = (JSCEngine*)self;
    if (e->interrupt.load()) return true;
    // Returning false does not re-arm the watchdog at this commit; re-arm explicitly.
    JSContextGroupSetExecutionTimeLimit(e->group, 0.2, shouldTerminate, self);
    return false;
  }
  void addFn(const char* name, JSObjectCallAsFunctionCallback cb) {
    JSStringRef n = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(ctx, JSContextGetGlobalObject(ctx), n, JSObjectMakeFunctionWithCallback(ctx, n, cb), kJSPropertyAttributeNone, nullptr);
    JSStringRelease(n);
  }
 public:
  ~JSCEngine() override {
    for (auto r : realms) JSGlobalContextRelease(r);
    if (ctx) JSGlobalContextRelease(ctx);
    if (group) JSContextGroupRelease(group);
    g_realms = nullptr;
  }
  const char* name() override { return "jsc"; }
  std::string version() override { return "JavaScriptCore JSCOnly (see report/notes-jsc.md for commit and tier)"; }
  bool init(const EngineOptions&, std::string&) override {   // no engine heap limit exists in the public or private API
    group = JSContextGroupCreate();
    ctx = JSGlobalContextCreateInGroup(group, nullptr);
    // Polled watchdog: every 0.2 s of JS execution JSC asks whether to terminate.
    JSContextGroupSetExecutionTimeLimit(group, 0.2, shouldTerminate, this);
    g_realms = &realms;
    addFn("__host_log", fnLog); addFn("__host_now", fnNow); addFn("__host_random", fnRandom);
    addFn("__host_read", fnRead); addFn("__host_write", fnWrite); addFn("__host_new_realm", fnNewRealm);
    return true;
  }
  bool eval(const std::string& src, const std::string& name, std::string& out, std::string& err) override {
    JSStringRef s = JSStringCreateWithUTF8CString(src.c_str()), u = JSStringCreateWithUTF8CString(name.c_str());
    JSValueRef exc = nullptr;
    JSValueRef r = JSEvaluateScript(ctx, s, nullptr, u, 1, &exc);
    JSStringRelease(s); JSStringRelease(u);
    if (!r) {
      if (!exc) { err = "terminated (execution time limit / interrupt)"; return false; }
      err = valueToStd(ctx, exc);
      if (JSValueIsObject(ctx, exc)) {
        JSStringRef k = JSStringCreateWithUTF8CString("stack");
        JSValueRef st = JSObjectGetProperty(ctx, (JSObjectRef)exc, k, nullptr); JSStringRelease(k);
        if (st && JSValueIsString(ctx, st)) err += "\n" + valueToStd(ctx, st);
      }
      return false;
    }
    out = valueToStd(ctx, r);
    return true;
  }
  void pumpJobs() override {}   // JSC drains the microtask queue when the outermost API call returns
  void requestInterrupt() override { interrupt = true; }
  bool supportsInterrupt() override { return true; }
  void clearInterrupt() override { interrupt = false; }
  HeapStats heapStats() override {
    HeapStats h;
    JSObjectRef st = JSGetMemoryUsageStatistics(ctx);
    auto get = [&](const char* k) -> int64_t {
      JSStringRef n = JSStringCreateWithUTF8CString(k); JSValueRef v = JSObjectGetProperty(ctx, st, n, nullptr); JSStringRelease(n);
      return v && JSValueIsNumber(ctx, v) ? (int64_t)JSValueToNumber(ctx, v, nullptr) : -1;
    };
    if (st) { h.used = get("heapSize"); h.capacity = get("heapCapacity"); }
    return h;
  }
  void collectGarbage() override { JSSynchronousGarbageCollectForDebugging(ctx); }
};
Engine* createEngine() { return new JSCEngine(); }
