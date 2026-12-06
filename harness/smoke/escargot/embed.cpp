// Escargot embedding probe. Uses only src/api/EscargotPublic.h plus a few bdwgc entry points
// (declared by hand below; they are linkable because gc-lib is linked statically).
// Modes: basic <file.js> | idle | recreate [N] | stack <threadStackMB> | oom-abort | oom-throw
//        | abuf-cap | interrupt-callback | interrupt-loop | bigparse <file.js>
#define ESCARGOT_EXPORT
#include "EscargotPublic.h"

#include <windows.h>
#include <psapi.h>
#include <process.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
// bdwgc (third_party/GCutil) API, not re-exported by EscargotPublic.h
typedef void* (*GC_oom_func)(size_t);
void GC_set_max_heap_size(size_t);
void GC_set_oom_fn(GC_oom_func);
size_t GC_get_heap_size(void);
size_t GC_get_free_bytes(void);
size_t GC_get_unmapped_bytes(void);
size_t GC_get_total_bytes(void);
size_t GC_get_memory_use(void);
size_t GC_get_gc_no(void);
}

using namespace Escargot;

struct Mem {
    size_t ws, priv;
};
static Mem procMem()
{
    PROCESS_MEMORY_COUNTERS_EX pmc;
    memset(&pmc, 0, sizeof(pmc));
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc));
    return { (size_t)pmc.WorkingSetSize, (size_t)pmc.PrivateUsage };
}
static void printMem(const char* tag)
{
    Mem m = procMem();
    printf("[mem] %-28s workingSet=%8.2f MB private=%8.2f MB | Memory::heapSize=%8.2f MB GC_free=%7.2f MB GC_unmapped=%7.2f MB gc#=%zu\n",
           tag, m.ws / 1048576.0, m.priv / 1048576.0, Memory::heapSize() / 1048576.0,
           GC_get_free_bytes() / 1048576.0, GC_get_unmapped_bytes() / 1048576.0, GC_get_gc_no());
    fflush(stdout);
}

static size_t g_abufQuota = (size_t)-1;
static size_t g_abufLive = 0;

class HostPlatform : public PlatformRef {
public:
    virtual void markJSJobEnqueued(ContextRef*) override { jobsEnqueued++; }
    virtual void markJSJobFromAnotherThreadExists(ContextRef*) override {}
    virtual LoadModuleResult onLoadModule(ContextRef*, ScriptRef*, StringRef*, ModuleType) override
    {
        return LoadModuleResult(ErrorObjectRef::Code::None, StringRef::createFromASCII("modules not supported by host"));
    }
    virtual void didLoadModule(ContextRef*, OptionalRef<ScriptRef>, ScriptRef*) override {}
    virtual void* onMallocArrayBufferObjectDataBuffer(size_t sizeInByte) override
    {
        if (g_abufLive + sizeInByte > g_abufQuota) {
            printf("[host] ArrayBuffer quota exceeded: live=%zu + req=%zu > quota=%zu -> returning nullptr\n", g_abufLive, sizeInByte, g_abufQuota);
            fflush(stdout);
            return nullptr;
        }
        g_abufLive += sizeInByte;
        return calloc(sizeInByte ? sizeInByte : 1, 1);
    }
    virtual void onFreeArrayBufferObjectDataBuffer(void* buffer, size_t sizeInByte, void*) override
    {
        g_abufLive -= sizeInByte;
        free(buffer);
    }
    static int jobsEnqueued;
};
int HostPlatform::jobsEnqueued = 0;

struct HostInterrupt {
    const char* why;
};
static std::atomic<bool> g_interruptRequested(false);
static int g_tickCount = 0;

static ValueRef* hostPrint(ExecutionStateRef* state, ValueRef*, size_t argc, ValueRef** argv, bool)
{
    std::string line;
    for (size_t i = 0; i < argc; i++) {
        if (i)
            line += " ";
        line += argv[i]->toString(state)->toStdUTF8String();
    }
    puts(line.c_str());
    fflush(stdout);
    return ValueRef::createUndefined();
}
static ValueRef* hostAdd(ExecutionStateRef* state, ValueRef*, size_t argc, ValueRef** argv, bool)
{
    double a = argc > 0 ? argv[0]->toNumber(state) : 0, b = argc > 1 ? argv[1]->toNumber(state) : 0;
    return ValueRef::create(a + b);
}
static ValueRef* hostThrow(ExecutionStateRef* state, ValueRef*, size_t, ValueRef**, bool)
{
    state->throwException(TypeErrorObjectRef::create(state, StringRef::createFromASCII("thrown from native")));
    return ValueRef::createUndefined();
}
// cooperative interruption point: throws a non-JS C++ exception that JS try/catch cannot intercept
static ValueRef* hostTick(ExecutionStateRef*, ValueRef*, size_t, ValueRef**, bool)
{
    g_tickCount++;
    if (g_interruptRequested.load())
        throw HostInterrupt{ "interrupt requested by watchdog" };
    return ValueRef::createUndefined();
}
static ValueRef* hostHeap(ExecutionStateRef*, ValueRef*, size_t, ValueRef**, bool)
{
    return ValueRef::create((double)Memory::heapSize());
}

static void addFn(ContextRef* ctx, const char* name, FunctionObjectRef::NativeFunctionPointer fn, size_t argc)
{
    struct P {
        const char* name;
        FunctionObjectRef::NativeFunctionPointer fn;
        size_t argc;
    } p = { name, fn, argc };
    Evaluator::execute(ctx, [](ExecutionStateRef* state, P* p) -> ValueRef* {
        ContextRef* ctx = state->context();
        AtomicStringRef* n = AtomicStringRef::create(ctx, p->name, strlen(p->name));
        FunctionObjectRef* f = FunctionObjectRef::create(state, FunctionObjectRef::NativeFunctionInfo(n, p->fn, p->argc, true, false));
        ctx->globalObject()->set(state, n->string(), f);
        return ValueRef::createUndefined(); }, &p);
}

static PersistentRefHolder<ContextRef> makeContext(VMInstanceRef* vm)
{
    PersistentRefHolder<ContextRef> ctx = ContextRef::create(vm);
    addFn(ctx.get(), "print", hostPrint, 1);
    addFn(ctx.get(), "hostAdd", hostAdd, 2);
    addFn(ctx.get(), "hostThrow", hostThrow, 0);
    addFn(ctx.get(), "hostTick", hostTick, 0);
    addFn(ctx.get(), "hostHeap", hostHeap, 0);
    return ctx;
}

// returns false on parse error or uncaught exception; prints result when verbose
static bool evalSource(ContextRef* ctx, const char* src, size_t len, const char* name, bool verbose = true, std::string* out = nullptr)
{
    auto parsed = ctx->scriptParser()->initializeScript(ScriptSourceRef::createFromUTF8(src, len), StringRef::createFromUTF8(name, strlen(name)), false);
    if (!parsed.isSuccessful()) {
        printf("[eval %s] PARSE ERROR: %s\n", name, parsed.parseErrorMessage->toStdUTF8String().c_str());
        return false;
    }
    auto r = Evaluator::execute(ctx, [](ExecutionStateRef* state, ScriptRef* script) -> ValueRef* { return script->execute(state); }, parsed.script.get());
    std::string s = r.resultOrErrorToString(ctx)->toStdUTF8String();
    if (out)
        *out = s;
    if (!r.isSuccessful()) {
        printf("[eval %s] UNCAUGHT: %s\n", name, s.c_str());
        for (size_t i = 0; i < r.stackTrace.size() && i < 3; i++)
            printf("    at %s (%s:%zu:%zu)\n", r.stackTrace[i].functionName->toStdUTF8String().c_str(), r.stackTrace[i].srcName->toStdUTF8String().c_str(), r.stackTrace[i].loc.line, r.stackTrace[i].loc.column);
        fflush(stdout);
        return false;
    }
    if (verbose) {
        printf("[eval %s] => %s\n", name, s.c_str());
        fflush(stdout);
    }
    return true;
}
static bool evalStr(ContextRef* ctx, const char* src, const char* name = "inline", bool verbose = true, std::string* out = nullptr)
{
    return evalSource(ctx, src, strlen(src), name, verbose, out);
}
static bool evalFile(ContextRef* ctx, const char* path, bool verbose = true)
{
    FILE* fp = fopen(path, "rb");
    if (!fp) {
        printf("cannot open %s\n", path);
        return false;
    }
    std::vector<char> buf;
    char tmp[65536];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), fp)) > 0)
        buf.insert(buf.end(), tmp, tmp + n);
    fclose(fp);
    return evalSource(ctx, buf.data(), buf.size(), path, verbose);
}
static int drainJobs(VMInstanceRef* vm, ContextRef* ctx)
{
    int n = 0;
    while (vm->hasPendingJob()) {
        auto r = vm->executePendingJob();
        n++;
        if (!r.isSuccessful())
            printf("[job] uncaught error in job: %s\n", r.resultOrErrorToString(ctx)->toStdUTF8String().c_str());
    }
    return n;
}

static const char* kRecursion = "var depth=0; function rec(){ depth++; return rec()+1; } var r; try { rec(); r='no error'; } catch(e) { r = e.name + ': ' + e.message; } r + ' at depth ' + depth";

static int modeBasic(const char* file)
{
    PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
    PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
    printf("version=%s buildDate=%s supportsThreading=%d codeCacheEnabled=%d compressibleString=%d reloadableString=%d\n", Globals::version(), Globals::buildDate(),
           (int)Globals::supportsThreading(), (int)vm->isCodeCacheEnabled(), (int)StringRef::isCompressibleStringEnabled(), (int)StringRef::isReloadableStringEnabled());
    printMem("after VM+context create");

    puts("--- 1. evaluate file from disk");
    bool ok = evalFile(ctx.get(), file, false);
    printf("evalFile ok=%d, pending jobs after sync part: hasPendingJob=%d (markJSJobEnqueued calls=%d)\n", (int)ok, (int)vm->hasPendingJob(), HostPlatform::jobsEnqueued);
    puts("--- 2. drain microtasks");
    int n = drainJobs(vm.get(), ctx.get());
    printf("drained %d jobs\n", n);

    puts("--- 3. native callbacks");
    evalStr(ctx.get(), "hostAdd(40, 2)");
    evalStr(ctx.get(), "try { hostThrow(); 'not thrown' } catch (e) { 'caught in JS: ' + e }");
    evalStr(ctx.get(), "hostThrow()", "uncaught-native-throw");
    evalStr(ctx.get(), "var later='pending'; Promise.resolve(5).then(v => { later = 'resolved ' + hostAdd(v, 1); }); later");
    printf("hasPendingJob=%d\n", (int)vm->hasPendingJob());
    printf("drained %d jobs\n", drainJobs(vm.get(), ctx.get()));
    evalStr(ctx.get(), "later");
    evalStr(ctx.get(), "syntax error here (", "parse-error");

    puts("--- 4. stack overflow (main thread, default 1 MB stack)");
    evalStr(ctx.get(), kRecursion, "recursion");

    puts("--- 5. heap statistics");
    printMem("before alloc");
    evalStr(ctx.get(), "var keep=[]; for (var i=0;i<200000;i++) keep.push({i:i, s:'x'+i}); keep.length");
    printMem("after 200k objects");
    printf("Memory::heapSize()=%zu Memory::totalSize()=%zu GC_get_memory_use()=%zu GC_get_total_bytes()=%zu\n", Memory::heapSize(), Memory::totalSize(), GC_get_memory_use(), GC_get_total_bytes());
    evalStr(ctx.get(), "keep=null; 0", "drop", false);
    Memory::gc();
    printMem("after drop + Memory::gc()");
    vm->enterIdleMode();
    printMem("after enterIdleMode()");
    return 0;
}

static int modeIdle()
{
    printMem("after Globals::initialize");
    PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
    PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
    evalStr(ctx.get(), "1+1", "inline", false);
    printMem("idle: VM+context, 1 eval");
    Memory::gc();
    printMem("idle: after Memory::gc()");
    vm->enterIdleMode();
    printMem("idle: after enterIdleMode()");
    return 0;
}

static void oneCycle(int i, bool work)
{
    PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
    PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
    if (work) {
        // ~ a few MB of garbage + live data + promise job + ArrayBuffer per instance
        evalStr(ctx.get(), "var a=[]; for (var i=0;i<50000;i++) a.push({i:i,s:'v'+i}); var b=new Uint8Array(1<<20); var done=0; Promise.resolve().then(()=>{done=1}); a.length", "cycle", false);
        drainJobs(vm.get(), ctx.get());
    } else {
        evalStr(ctx.get(), "1+1", "cycle", false);
    }
    ctx->clearRelatedQueuedJobs();
    vm->clearCachesRelatedWithContext();
    ctx.release();
    vm.release();
}

static int modeRecreate(int n, bool work)
{
    printMem("start (no VM yet)");
    for (int i = 1; i <= n; i++) {
        oneCycle(i, work);
        Memory::gc();
        if (i == 1 || i == 2 || i == 5 || i == 10 || i == 25 || i == 50 || i == 75 || i == n) {
            char tag[64];
            snprintf(tag, sizeof(tag), "after %d create/destroy", i);
            printMem(tag);
        }
    }
    for (int i = 0; i < 5; i++)
        Memory::gc();
    printMem("after 5 extra Memory::gc()");
    printf("ArrayBuffer bytes still live in host allocator: %zu\n", g_abufLive);
    return 0;
}

struct StackArg {
    int result;
};
static unsigned __stdcall stackThread(void* p)
{
    Globals::initializeThread();
    {
        PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
        PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
        ULONG_PTR lo, hi;
        GetCurrentThreadStackLimits(&lo, &hi);
        printf("thread stack reserve = %.2f MB\n", (hi - lo) / 1048576.0);
        evalStr(ctx.get(), kRecursion, "recursion-in-thread");
        evalStr(ctx.get(), "var d2=0; function f(){ d2++; return [1].map(f); } try { f(); } catch(e) { e.name + ' (native-mixed) at depth ' + d2 }", "recursion-mixed");
        evalStr(ctx.get(), "var s='['.repeat(200000); try { JSON.parse(s) } catch(e) { 'JSON.parse deep nesting: ' + e.name }", "deep-json");
        evalStr(ctx.get(), "try { eval('('.repeat(100000) + '1' + ')'.repeat(100000)); 'parsed' } catch(e) { 'deeply nested parens in parser: ' + e.name + ': ' + e.message }", "deep-parse");
        evalStr(ctx.get(), "try { new RegExp('(a*)*b').test('a'.repeat(30)+'c'); var r = /^(?:a|aa)+$/.test('a'.repeat(50000)); 'regex deep ok ' + r } catch(e) { 'regex: ' + e.name + ': ' + e.message }", "deep-regex");
    }
    Memory::gc();
    Globals::finalizeThread();
    return 0;
}
static int modeStack(int mb)
{
    if (!Globals::supportsThreading()) {
        puts("threading not supported in this build; running on main thread only");
        PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
        PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
        evalStr(ctx.get(), kRecursion, "recursion");
        return 0;
    }
    HANDLE h = (HANDLE)_beginthreadex(nullptr, (unsigned)mb * 1024 * 1024, stackThread, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
    return 0;
}

static const char* kAllocLoop = "var hold=[]; var n=0; try { while(true){ hold.push(new Array(1024).fill(n++)); if (n % 2000 == 0) print('  allocated arrays: ' + n + ' heap=' + (hostHeap()/1048576).toFixed(1) + ' MB'); } } catch (e) { print('JS caught: ' + e); 'js-caught' }";

static int modeOomAbort()
{
    PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
    PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
    GC_set_max_heap_size(48 * 1024 * 1024);
    puts("GC_set_max_heap_size(48 MB); default Escargot oom handler; running unbounded allocation loop...");
    fflush(stdout);
    evalStr(ctx.get(), kAllocLoop, "alloc-loop");
    puts("UNEXPECTED: returned from allocation loop");
    return 0;
}

struct HostOOM {
    size_t requested;
};
static int modeOomThrow()
{
    {
        PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
        PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
        GC_set_max_heap_size(48 * 1024 * 1024);
        GC_set_oom_fn([](size_t sz) -> void* { throw HostOOM{ sz }; });
        puts("GC_set_max_heap_size(48 MB); host oom_fn throws C++ HostOOM; running unbounded allocation loop...");
        fflush(stdout);
        try {
            evalStr(ctx.get(), kAllocLoop, "alloc-loop");
            puts("UNEXPECTED: returned from allocation loop");
        } catch (const HostOOM& e) {
            printf("host caught HostOOM (requested %zu bytes) outside Evaluator::execute\n", e.requested);
            printMem("at HostOOM");
        }
        // The VM unwound through engine frames without cleanup: treat it as poisoned, drop it.
        ctx.release();
        vm.release();
    }
    Memory::gc();
    Memory::gc();
    printMem("after dropping VM + gc");
    {
        PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
        PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
        bool ok = evalStr(ctx.get(), "var a=[]; for (var i=0;i<100000;i++) a.push({i:i}); 'fresh VM works, ' + a.length", "after-oom");
        evalStr(ctx.get(), "var z=0; Promise.resolve().then(()=>{z=7}); 0", "x", false);
        drainJobs(vm.get(), ctx.get());
        evalStr(ctx.get(), "'job in fresh VM ran: ' + z");
        printMem("fresh VM after OOM");
        return ok ? 0 : 1;
    }
}

static int modeAbufCap()
{
    PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
    PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
    g_abufQuota = 16 * 1024 * 1024;
    puts("host ArrayBuffer quota = 16 MB (PlatformRef::onMallocArrayBufferObjectDataBuffer returns nullptr beyond it)");
    evalStr(ctx.get(), "try { var x = new ArrayBuffer(300*1024*1024); 'allocated ' + x.byteLength } catch (e) { 'JS caught: ' + e }", "abuf-over-engine-max");
    evalStr(ctx.get(), "var ok = new ArrayBuffer(8*1024*1024); 'allocated ' + ok.byteLength", "abuf-ok");
    fflush(stdout);
    evalStr(ctx.get(), "try { var x = new ArrayBuffer(32*1024*1024); var u = new Uint8Array(x); 'allocated ' + x.byteLength + ' first byte write: ' + (u[0] = 1) } catch (e) { 'JS caught: ' + e }", "abuf-over-quota");
    return 0;
}

static unsigned __stdcall watchdog(void* p)
{
    Sleep((DWORD)(uintptr_t)p);
    g_interruptRequested.store(true);
    return 0;
}
static int modeInterruptCallback()
{
    PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
    PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
    HANDLE h = (HANDLE)_beginthreadex(nullptr, 0, watchdog, (void*)(uintptr_t)1000, 0, nullptr);
    puts("JS: while(true){ try { hostTick(); } catch(e) {} finally { fin++ } }  -- watchdog sets flag after 1 s, hostTick throws C++ HostInterrupt");
    fflush(stdout);
    DWORD t0 = GetTickCount();
    try {
        evalStr(ctx.get(), "var fin=0; while(true){ try { hostTick(); } catch(e) { print('JS caught?! ' + e) } finally { fin++; } }", "tick-loop");
        puts("UNEXPECTED: loop returned");
    } catch (const HostInterrupt& e) {
        printf("host caught HostInterrupt after %lu ms, %d ticks: %s\n", GetTickCount() - t0, g_tickCount, e.why);
    }
    WaitForSingleObject(h, INFINITE);
    g_interruptRequested.store(false);
    // is the same VM/context still usable afterwards?
    bool ok = evalStr(ctx.get(), "'same context after interrupt: fin=' + fin + ' 6*7=' + hostAdd(36,6)", "post-interrupt");
    evalStr(ctx.get(), "var pz=0; Promise.resolve().then(()=>{pz=1}); 0", "x", false);
    drainJobs(vm.get(), ctx.get());
    evalStr(ctx.get(), "'jobs still run: ' + pz + '; recursion still guarded: ' + (function(){ try { (function r(){ r() })() } catch(e) { return e.name } })()");
    return ok ? 0 : 1;
}
static unsigned __stdcall killer(void* p)
{
    Sleep((DWORD)(uintptr_t)p);
    puts("watchdog: 3 s elapsed, `while(true){}` still running; no engine API can stop it from another thread -> TerminateProcess");
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 42);
    return 0;
}
static int modeInterruptLoop()
{
    PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
    PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
    _beginthreadex(nullptr, 0, killer, (void*)(uintptr_t)3000, 0, nullptr);
    puts("JS: while(true){}  (no calls, no allocation)");
    fflush(stdout);
    evalStr(ctx.get(), "while(true){}", "busy-loop");
    puts("UNEXPECTED: loop returned");
    return 0;
}

static int modeBigParse(const char* file)
{
    PersistentRefHolder<VMInstanceRef> vm = VMInstanceRef::create();
    PersistentRefHolder<ContextRef> ctx = makeContext(vm.get());
    printMem("before");
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    bool ok = evalFile(ctx.get(), file, false);
    QueryPerformanceCounter(&b);
    printf("evalFile(%s) ok=%d in %.1f ms\n", file, (int)ok, (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
    drainJobs(vm.get(), ctx.get());
    printMem("after eval");
    Memory::gc();
    printMem("after gc");
    vm->enterIdleMode();
    printMem("after enterIdleMode");
    return ok ? 0 : 1;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    const char* mode = argc > 1 ? argv[1] : "idle";
    Mem m0 = procMem();
    printf("[mem] %-28s workingSet=%8.2f MB private=%8.2f MB (pointer size %d)\n", "process start (no engine)", m0.ws / 1048576.0, m0.priv / 1048576.0, (int)sizeof(void*));
    HostPlatform* platform = new HostPlatform();
    Globals::initialize(platform);
    int rc = 2;
    if (!strcmp(mode, "basic") && argc > 2)
        rc = modeBasic(argv[2]);
    else if (!strcmp(mode, "idle"))
        rc = modeIdle();
    else if (!strcmp(mode, "recreate"))
        rc = modeRecreate(argc > 2 ? atoi(argv[2]) : 100, !(argc > 3 && !strcmp(argv[3], "light")));
    else if (!strcmp(mode, "stack"))
        rc = modeStack(argc > 2 ? atoi(argv[2]) : 8);
    else if (!strcmp(mode, "oom-abort"))
        rc = modeOomAbort();
    else if (!strcmp(mode, "oom-throw"))
        rc = modeOomThrow();
    else if (!strcmp(mode, "abuf-cap"))
        rc = modeAbufCap();
    else if (!strcmp(mode, "interrupt-callback"))
        rc = modeInterruptCallback();
    else if (!strcmp(mode, "interrupt-loop"))
        rc = modeInterruptLoop();
    else if (!strcmp(mode, "bigparse") && argc > 2)
        rc = modeBigParse(argv[2]);
    else
        printf("unknown mode %s\n", mode);
    Memory::gc();
    printMem("before Globals::finalize");
    Globals::finalize();
    Mem m1 = procMem();
    printf("[mem] %-28s workingSet=%8.2f MB private=%8.2f MB\n", "after Globals::finalize", m1.ws / 1048576.0, m1.priv / 1048576.0);
    return rc;
}
