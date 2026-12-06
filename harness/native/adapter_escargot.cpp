// Samsung Escargot adapter (public C++ API, src/api/EscargotPublic.h).
#define ESCARGOT_EXPORT
#include "EscargotPublic.h"
#include "engine.h"
#include <cstring>
#include <vector>

extern "C" {  // bdwgc entry points from the statically linked GC (not re-exported by the public header)
typedef void* (*GC_oom_func)(size_t);
void GC_set_max_heap_size(size_t);
void GC_set_oom_fn(GC_oom_func);
size_t GC_get_heap_size(void);
size_t GC_get_free_bytes(void);
size_t GC_get_unmapped_bytes(void);
}
using namespace Escargot;

namespace {
struct HostOOM { size_t requested; };
class HostPlatform : public PlatformRef {
 public:
  void markJSJobEnqueued(ContextRef*) override {}
  void markJSJobFromAnotherThreadExists(ContextRef*) override {}
  LoadModuleResult onLoadModule(ContextRef*, ScriptRef*, StringRef*, ModuleType) override {
    return LoadModuleResult(ErrorObjectRef::Code::None, StringRef::createFromASCII("modules not supported"));
  }
  void didLoadModule(ContextRef*, OptionalRef<ScriptRef>, ScriptRef*) override {}
};
std::string str(ExecutionStateRef* s, ValueRef* v) { return v->toString(s)->toStdUTF8String(); }
ValueRef* fnLog(ExecutionStateRef* s, ValueRef*, size_t argc, ValueRef** argv, bool) { if (argc) host_log(str(s, argv[0])); return ValueRef::createUndefined(); }
ValueRef* fnNow(ExecutionStateRef*, ValueRef*, size_t, ValueRef**, bool) { return ValueRef::create(host_now()); }
ValueRef* fnRandom(ExecutionStateRef*, ValueRef*, size_t, ValueRef**, bool) { return ValueRef::create(host_random()); }
ValueRef* fnRead(ExecutionStateRef* s, ValueRef*, size_t argc, ValueRef** argv, bool) {
  std::string out, p = argc ? str(s, argv[0]) : "";
  if (!host_read(p, out)) { s->throwException(ErrorObjectRef::create(s, ErrorObjectRef::Code::ReferenceError, StringRef::createFromUTF8(("cannot read " + p).c_str(), p.size() + 12))); }
  return StringRef::createFromUTF8(out.data(), out.size());
}
ValueRef* fnWrite(ExecutionStateRef* s, ValueRef*, size_t argc, ValueRef** argv, bool) {
  if (argc < 2) return ValueRef::create(false);
  return ValueRef::create(host_write(str(s, argv[0]), str(s, argv[1])));
}
std::vector<PersistentRefHolder<ContextRef>>* g_realms;
ValueRef* fnNewRealm(ExecutionStateRef* s, ValueRef*, size_t, ValueRef**, bool) {
  PersistentRefHolder<ContextRef> c = ContextRef::create(s->context()->vmInstance());
  ValueRef* g = c->globalObject();
  g_realms->push_back(std::move(c));
  return g;
}
bool g_globalsInit = false;
}  // namespace

class EscargotEngine : public Engine {
  PersistentRefHolder<VMInstanceRef> vm;
  PersistentRefHolder<ContextRef> ctx;
  std::vector<PersistentRefHolder<ContextRef>> realms;
  bool poisoned = false;
  void addFn(const char* name, FunctionObjectRef::NativeFunctionPointer fn, size_t argc) {
    struct P { const char* name; FunctionObjectRef::NativeFunctionPointer fn; size_t argc; } p = {name, fn, argc};
    Evaluator::execute(ctx.get(), [](ExecutionStateRef* state, P* p) -> ValueRef* {
      ContextRef* c = state->context();
      AtomicStringRef* n = AtomicStringRef::create(c, p->name, strlen(p->name));
      c->globalObject()->set(state, n->string(), FunctionObjectRef::create(state, FunctionObjectRef::NativeFunctionInfo(n, p->fn, p->argc, true, false)));
      return ValueRef::createUndefined(); }, &p);
  }
 public:
  ~EscargotEngine() override {
    realms.clear();
    if (ctx) { ctx->clearRelatedQueuedJobs(); vm->clearCachesRelatedWithContext(); ctx.release(); }
    if (vm) vm.release();
    g_realms = nullptr;
    Memory::gc(); Memory::gc();
  }
  const char* name() override { return "escargot"; }
  std::string version() override { return Globals::version(); }
  bool init(const EngineOptions& opt, std::string& err) override {
    if (!g_globalsInit) { Globals::initialize(new HostPlatform()); g_globalsInit = true; }
    // NOTE: the GC heap limit is process-global (one bdwgc heap for all VM instances).
    GC_set_max_heap_size(opt.heapLimitBytes);
    GC_set_oom_fn([](size_t sz) -> void* { throw HostOOM{sz}; });
    vm = VMInstanceRef::create();
    ctx = ContextRef::create(vm.get());
    g_realms = &realms;
    addFn("__host_log", fnLog, 1); addFn("__host_now", fnNow, 0); addFn("__host_random", fnRandom, 0);
    addFn("__host_read", fnRead, 1); addFn("__host_write", fnWrite, 2); addFn("__host_new_realm", fnNewRealm, 0);
    return true;
  }
  bool eval(const std::string& src, const std::string& name, std::string& out, std::string& err) override {
    if (poisoned) { err = "VM discarded after out-of-memory"; return false; }
    try {
      auto parsed = ctx->scriptParser()->initializeScript(ScriptSourceRef::createFromUTF8(src.data(), src.size()), StringRef::createFromUTF8(name.data(), name.size()), false);
      if (!parsed.isSuccessful()) { err = "SyntaxError: " + parsed.parseErrorMessage->toStdUTF8String(); return false; }
      auto r = Evaluator::execute(ctx.get(), [](ExecutionStateRef* state, ScriptRef* script) -> ValueRef* { return script->execute(state); }, parsed.script.get());
      std::string s = r.resultOrErrorToString(ctx.get())->toStdUTF8String();
      if (!r.isSuccessful()) {
        err = s;
        for (size_t i = 0; i < r.stackTrace.size() && i < 6; i++)
          err += "\n    at " + r.stackTrace[i].functionName->toStdUTF8String() + " (" + r.stackTrace[i].srcName->toStdUTF8String() + ":" + std::to_string(r.stackTrace[i].loc.line) + ":" + std::to_string(r.stackTrace[i].loc.column) + ")";
        return false;
      }
      out = s; return true;
    } catch (const HostOOM& e) {
      poisoned = true;  // unwound through engine frames: this VM must not be reused
      err = "out of memory (GC heap limit; requested " + std::to_string(e.requested) + " bytes); VM must be discarded";
      return false;
    }
  }
  void pumpJobs() override {
    if (poisoned) return;
    try {
      while (vm->hasPendingJob()) {
        auto r = vm->executePendingJob();
        if (!r.isSuccessful()) host_log("[job exception] " + r.resultOrErrorToString(ctx.get())->toStdUTF8String());
      }
    } catch (const HostOOM&) { poisoned = true; }
  }
  void requestInterrupt() override {}          // Escargot has no API to stop running JS from another thread
  bool supportsInterrupt() override { return false; }
  void clearInterrupt() override {}
  HeapStats heapStats() override {
    HeapStats h; h.capacity = (int64_t)GC_get_heap_size(); h.used = (int64_t)(GC_get_heap_size() - GC_get_free_bytes() - GC_get_unmapped_bytes()); return h;
  }
  void collectGarbage() override { Memory::gc(); }
};
Engine* createEngine() { return new EscargotEngine(); }
