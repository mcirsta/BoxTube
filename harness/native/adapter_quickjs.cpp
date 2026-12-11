// QuickJS-NG adapter.
#include "engine.h"
extern "C" {
#include "quickjs.h"
}
#include <atomic>
#include <cstring>

static JSValue fn_log(JSContext* c, JSValueConst, int argc, JSValueConst* argv) {
  size_t n; const char* s = JS_ToCStringLen(c, &n, argv[0]); if (!s) return JS_EXCEPTION;
  host_log(std::string(s, n)); JS_FreeCString(c, s); return JS_UNDEFINED;
}
static JSValue fn_now(JSContext* c, JSValueConst, int, JSValueConst*) { return JS_NewFloat64(c, host_now()); }
static JSValue fn_random(JSContext* c, JSValueConst, int, JSValueConst*) { return JS_NewFloat64(c, host_random()); }
static JSValue fn_read(JSContext* c, JSValueConst, int argc, JSValueConst* argv) {
  const char* p = JS_ToCString(c, argv[0]); if (!p) return JS_EXCEPTION;
  std::string out; bool ok = host_read(p, out);
  JSValue r = ok ? JS_NewStringLen(c, out.data(), out.size()) : JS_ThrowReferenceError(c, "cannot read %s", p);
  JS_FreeCString(c, p); return r;
}
static JSValue fn_write(JSContext* c, JSValueConst, int argc, JSValueConst* argv) {
  const char* p = JS_ToCString(c, argv[0]); size_t n; const char* s = JS_ToCStringLen(c, &n, argv[1]);
  if (!p || !s) return JS_EXCEPTION;
  bool ok = host_write(p, std::string(s, n));
  JS_FreeCString(c, p); JS_FreeCString(c, s); return JS_NewBool(c, ok);
}
static JSValue fn_http(JSContext* c, JSValueConst, int argc, JSValueConst* argv) {
  std::string a[4];
  for (int i = 0; i < 4 && i < argc; i++) { size_t n; const char* s = JS_ToCStringLen(c, &n, argv[i]); if (!s) return JS_EXCEPTION; a[i].assign(s, n); JS_FreeCString(c, s); }
  std::string meta, err;
  if (!host_http(a[0], a[1], a[2], a[3], meta, err)) return JS_ThrowTypeError(c, "http: %s", err.c_str());
  return JS_NewStringLen(c, meta.data(), meta.size());
}
static JSValue fn_http_body(JSContext* c, JSValueConst, int, JSValueConst*) { const std::string& b = host_http_body(); return JS_NewStringLen(c, b.data(), b.size()); }
static JSValue fn_new_realm(JSContext* c, JSValueConst, int, JSValueConst*) {
  JSContext* n = JS_NewContext(JS_GetRuntime(c));  // second realm in the same runtime
  JSValue g = JS_GetGlobalObject(n);
  JS_FreeContext(n);  // the global object keeps the realm alive
  return g;
}

class QuickJSEngine : public Engine {
  JSRuntime* rt = nullptr; JSContext* ctx = nullptr;
  std::atomic<bool> interrupt{false};
  static int onInterrupt(JSContext*, void* opaque) { return ((QuickJSEngine*)opaque)->interrupt.load() ? 1 : 0; }
  std::string exceptionString() {
    JSValue ex = JS_GetException(ctx); std::string s;
    const char* m = JS_ToCString(ctx, ex); if (m) { s = m; JS_FreeCString(ctx, m); }
    JSValue st = JS_GetPropertyStr(ctx, ex, "stack");
    if (!JS_IsUndefined(st) && !JS_IsException(st)) { const char* t = JS_ToCString(ctx, st); if (t) { s += "\n"; s += t; JS_FreeCString(ctx, t); } }
    JS_FreeValue(ctx, st); JS_FreeValue(ctx, ex); return s;
  }
  bool finish(JSValue v, std::string& out, std::string& err) {
    if (JS_IsException(v)) { err = exceptionString(); return false; }
    size_t n; const char* s = JS_ToCStringLen(ctx, &n, v);
    if (s) { out.assign(s, n); JS_FreeCString(ctx, s); } else { JS_FreeValue(ctx, JS_GetException(ctx)); out.clear(); }
    JS_FreeValue(ctx, v); return true;
  }
 public:
  ~QuickJSEngine() override { if (ctx) JS_FreeContext(ctx); if (rt) JS_FreeRuntime(rt); }
  const char* name() override { return "quickjs-ng"; }
  std::string version() override { return JS_GetVersion(); }
  bool init(const EngineOptions& opt, std::string& err) override {
    rt = JS_NewRuntime(); if (!rt) { err = "JS_NewRuntime"; return false; }
    if (opt.heapLimitBytes) JS_SetMemoryLimit(rt, opt.heapLimitBytes);
    JS_SetMaxStackSize(rt, opt.stackLimitBytes ? opt.stackLimitBytes : 768 * 1024);
    JS_SetInterruptHandler(rt, onInterrupt, this);
    ctx = JS_NewContext(rt); if (!ctx) { err = "JS_NewContext"; return false; }
    JSValue g = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, g, "__host_log", JS_NewCFunction(ctx, fn_log, "__host_log", 1));
    JS_SetPropertyStr(ctx, g, "__host_now", JS_NewCFunction(ctx, fn_now, "__host_now", 0));
    JS_SetPropertyStr(ctx, g, "__host_random", JS_NewCFunction(ctx, fn_random, "__host_random", 0));
    JS_SetPropertyStr(ctx, g, "__host_read", JS_NewCFunction(ctx, fn_read, "__host_read", 1));
    JS_SetPropertyStr(ctx, g, "__host_write", JS_NewCFunction(ctx, fn_write, "__host_write", 2));
    JS_SetPropertyStr(ctx, g, "__host_http", JS_NewCFunction(ctx, fn_http, "__host_http", 4));
    JS_SetPropertyStr(ctx, g, "__host_http_body", JS_NewCFunction(ctx, fn_http_body, "__host_http_body", 0));
    JS_SetPropertyStr(ctx, g, "__host_new_realm", JS_NewCFunction(ctx, fn_new_realm, "__host_new_realm", 0));
    JS_FreeValue(ctx, g);
    return true;
  }
  bool eval(const std::string& src, const std::string& name, std::string& out, std::string& err) override {
    return finish(JS_Eval(ctx, src.c_str(), src.size(), name.c_str(), JS_EVAL_TYPE_GLOBAL), out, err);
  }
  void pumpJobs() override {
    JSContext* c; int r;
    while ((r = JS_ExecutePendingJob(rt, &c)) > 0) {}
    if (r < 0) { host_log("[job exception] " + exceptionString()); }
  }
  void requestInterrupt() override { interrupt = true; }
  bool supportsInterrupt() override { return true; }
  void clearInterrupt() override { interrupt = false; }
  HeapStats heapStats() override {
    JSMemoryUsage u; JS_ComputeMemoryUsage(rt, &u); HeapStats h; h.used = u.memory_used_size; h.capacity = u.malloc_size; return h;
  }
  void collectGarbage() override { JS_RunGC(rt); }
  bool compileToCache(const std::string& src, const std::string& name, std::string& blob, std::string& err) override {
    JSValue fn = JS_Eval(ctx, src.c_str(), src.size(), name.c_str(), JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(fn)) { err = exceptionString(); return false; }
    size_t n; uint8_t* b = JS_WriteObject(ctx, &n, fn, JS_WRITE_OBJ_BYTECODE);
    JS_FreeValue(ctx, fn);
    if (!b) { err = exceptionString(); return false; }
    blob.assign((const char*)b, n); js_free(ctx, b); return true;
  }
  bool evalCache(const std::string& blob, const std::string&, std::string& out, std::string& err) override {
    JSValue fn = JS_ReadObject(ctx, (const uint8_t*)blob.data(), blob.size(), JS_READ_OBJ_BYTECODE);
    if (JS_IsException(fn)) { err = exceptionString(); return false; }
    return finish(JS_EvalFunction(ctx, fn), out, err);
  }
};
Engine* createEngine() { return new QuickJSEngine(); }
