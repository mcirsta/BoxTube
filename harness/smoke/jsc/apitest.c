/* Tiny embedder against the JavaScriptCore C API (JSCOnly port, static lib).
 * Usage: apitest <mode> [args]
 *   file <path.js>    evaluate a file from disk, with native print(); microtasks drain on API exit
 *   basic             native callback, microtask drain, stack limit, heap stats
 *   timeout           JSContextGroupSetExecutionTimeLimit vs while(true){}
 *   oom <kind> [MB]   optional job-object commit limit in MB; kind = objects | strings | arraybuffer | typedarray  (run in its own process)
 *   churn [n]         create/destroy n VMs+contexts, report process memory
 *   idle              create one context, evaluate "1", report memory
 * JSC options are taken from JSC_<optionName> environment variables (read once at first JSC init).
 */
#include <JavaScriptCore/JavaScript.h>
#include <JavaScriptCore/JSContextRefPrivate.h>
#include <JavaScriptCore/JSBasePrivate.h>
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* exported by JavaScriptCore (API/JSBase.cpp) but declared in no installed header */
JS_EXPORT void JSSynchronousGarbageCollectForDebugging(JSContextRef ctx);

static void mem(const char* tag)
{
    PROCESS_MEMORY_COUNTERS_EX pmc;
    memset(&pmc, 0, sizeof(pmc));
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc));
    printf("[mem] %-28s workingSet=%8.2f MB  privateBytes=%8.2f MB  peakWS=%8.2f MB\n", tag,
        pmc.WorkingSetSize / 1048576.0, pmc.PrivateUsage / 1048576.0, pmc.PeakWorkingSetSize / 1048576.0);
    fflush(stdout);
}

/* Lists committed MEM_PRIVATE regions >= 4 MB: shows where commit charge (private bytes) comes from. */
static void regions(void)
{
    MEMORY_BASIC_INFORMATION mi;
    char* p = 0;
    while (VirtualQuery(p, &mi, sizeof(mi)) == sizeof(mi)) {
        if (mi.State == MEM_COMMIT && mi.Type == MEM_PRIVATE && mi.RegionSize >= (4u << 20))
            printf("[region] base=%p size=%8.2f MB protect=0x%lx allocBase=%p\n", mi.BaseAddress, mi.RegionSize / 1048576.0, mi.Protect, mi.AllocationBase);
        p = (char*)mi.BaseAddress + mi.RegionSize;
    }
}

static char* toUTF8(JSContextRef ctx, JSValueRef v)
{
    JSValueRef exc = NULL;
    JSStringRef s = JSValueToStringCopy(ctx, v, &exc);
    if (!s) return _strdup("<unprintable>");
    size_t n = JSStringGetMaximumUTF8CStringSize(s);
    char* buf = (char*)malloc(n);
    JSStringGetUTF8CString(s, buf, n);
    JSStringRelease(s);
    return buf;
}

static JSValueRef nativePrint(JSContextRef ctx, JSObjectRef fn, JSObjectRef thisObj, size_t argc, const JSValueRef argv[], JSValueRef* exc)
{
    for (size_t i = 0; i < argc; i++) {
        char* s = toUTF8(ctx, argv[i]);
        printf("%s%s", i ? " " : "", s);
        free(s);
    }
    printf("\n");
    fflush(stdout);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef nativeAdd(JSContextRef ctx, JSObjectRef fn, JSObjectRef thisObj, size_t argc, const JSValueRef argv[], JSValueRef* exc)
{
    if (argc != 2) {
        JSStringRef m = JSStringCreateWithUTF8CString("nativeAdd needs 2 args");
        JSValueRef a[1] = { JSValueMakeString(ctx, m) };
        JSStringRelease(m);
        *exc = JSObjectMakeError(ctx, 1, a, NULL);
        return JSValueMakeUndefined(ctx);
    }
    return JSValueMakeNumber(ctx, JSValueToNumber(ctx, argv[0], NULL) + JSValueToNumber(ctx, argv[1], NULL));
}

static void addFn(JSGlobalContextRef ctx, const char* name, JSObjectCallAsFunctionCallback cb)
{
    JSStringRef n = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(ctx, JSContextGetGlobalObject(ctx), n, JSObjectMakeFunctionWithCallback(ctx, n, cb), kJSPropertyAttributeNone, NULL);
    JSStringRelease(n);
}

/* Evaluates src; prints result or exception. Returns 1 on success. */
static int eval(JSGlobalContextRef ctx, const char* src, const char* url, int quiet)
{
    JSStringRef s = JSStringCreateWithUTF8CString(src);
    JSStringRef u = JSStringCreateWithUTF8CString(url);
    JSValueRef exc = NULL;
    JSValueRef r = JSEvaluateScript(ctx, s, NULL, u, 1, &exc);
    JSStringRelease(s);
    JSStringRelease(u);
    if (!r) {
        if (exc) {
            char* e = toUTF8(ctx, exc);
            printf("  [%s] EXCEPTION: %s\n", url, e);
            free(e);
        } else
            printf("  [%s] returned NULL with NO exception (terminated)\n", url);
        fflush(stdout);
        return 0;
    }
    if (!quiet) {
        char* t = toUTF8(ctx, r);
        printf("  [%s] => %s\n", url, t);
        free(t);
        fflush(stdout);
    }
    return 1;
}

static char* readFile(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* b = (char*)malloc(n + 1);
    fread(b, 1, n, f);
    b[n] = 0;
    fclose(f);
    return b;
}

static JSGlobalContextRef newCtx(JSContextGroupRef group)
{
    JSGlobalContextRef ctx = JSGlobalContextCreateInGroup(group, NULL);
    addFn(ctx, "print", nativePrint);
    addFn(ctx, "nativeAdd", nativeAdd);
    return ctx;
}

static int shouldTerminateCalls;
static bool shouldTerminate(JSContextRef ctx, void* context)
{
    shouldTerminateCalls++;
    printf("  shouldTerminate callback #%d\n", shouldTerminateCalls);
    if (shouldTerminateCalls >= 2)
        return true;
    /* First time: grant another period. NOTE: merely returning false does NOT re-arm the watchdog at this
     * commit (Watchdog::shouldTerminate's callbackAlreadyStartedTimer is always true) and the script then
     * runs forever; re-arming explicitly from inside the callback works. Set APITEST_NO_REARM=1 to see the hang. */
    if (!getenv("APITEST_NO_REARM"))
        JSContextGroupSetExecutionTimeLimit((JSContextGroupRef)context, 0.5, shouldTerminate, context);
    return false;
}

static double nowMs(void)
{
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return c.QuadPart * 1000.0 / f.QuadPart;
}

int main(int argc, char** argv)
{
    const char* mode = argc > 1 ? argv[1] : "basic";
    setvbuf(stdout, NULL, _IONBF, 0);

    if (!strcmp(mode, "idle")) {
        mem("before JSC init");
        JSGlobalContextRef ctx = newCtx(NULL);
        eval(ctx, "1", "idle", 1);
        mem("one context, evaluated '1'");
        JSGarbageCollect(ctx);
        Sleep(1500);
        mem("after GC + 1.5s");
        regions();
        JSGlobalContextRelease(ctx);
        return 0;
    }

    if (!strcmp(mode, "file")) {
        char* src = readFile(argv[2]);
        if (!src) { printf("cannot read %s\n", argv[2]); return 2; }
        JSGlobalContextRef ctx = newCtx(NULL);
        int ok = eval(ctx, src, argv[2], 1);
        /* No explicit pump: the microtask queue was drained when JSEvaluateScript released the API lock. */
        JSGlobalContextRelease(ctx);
        return ok ? 0 : 1;
    }

    if (!strcmp(mode, "basic")) {
        JSGlobalContextRef ctx = newCtx(NULL);
        printf("== native callback\n");
        eval(ctx, "nativeAdd(40, 2)", "native", 0);
        eval(ctx, "try { nativeAdd(1) } catch (e) { 'caught: ' + e.message }", "native-exc", 0);

        printf("== microtasks (no run loop)\n");
        eval(ctx, "var log = []; Promise.resolve().then(() => log.push('then1')).then(() => log.push('then2'));"
                  "(async () => { await 0; log.push('await'); })(); log.push('sync'); log.join()", "micro-during", 0);
        eval(ctx, "log.join()", "micro-after-return", 0);
        /* calling a JS function through the API also drains on return */
        eval(ctx, "function schedule() { Promise.resolve().then(() => log.push('fromCall')); return log.length; }", "def", 1);
        {
            JSStringRef n = JSStringCreateWithUTF8CString("schedule");
            JSObjectRef f = (JSObjectRef)JSObjectGetProperty(ctx, JSContextGetGlobalObject(ctx), n, NULL);
            JSStringRelease(n);
            JSObjectCallAsFunction(ctx, f, NULL, 0, NULL, NULL);
        }
        eval(ctx, "log.join()", "micro-after-call", 0);
        eval(ctx, "typeof setTimeout + ' ' + typeof queueMicrotask + ' ' + typeof console", "globals", 0);

        printf("== stack limit\n");
        eval(ctx, "var depth = 0; function r() { depth++; r(); } try { r(); } catch (e) { e.constructor.name + ': ' + e.message + ' at depth ' + depth }", "stack", 0);

        printf("== heap statistics (JSGetMemoryUsageStatistics)\n");
        eval(ctx, "var keep = []; for (var i = 0; i < 200000; i++) keep.push({i, s: 'x' + i}); keep.length", "alloc", 0);
        {
            JSObjectRef stats = JSGetMemoryUsageStatistics(ctx);
            JSStringRef json = JSValueCreateJSONString(ctx, stats, 0, NULL);
            size_t n = JSStringGetMaximumUTF8CStringSize(json);
            char* b = (char*)malloc(n);
            JSStringGetUTF8CString(json, b, n);
            b[700 < n - 1 ? 700 : n - 1] = 0;
            printf("  %s...\n", b);
            free(b);
            JSStringRelease(json);
        }
        mem("200k objects live");
        eval(ctx, "keep = null; 0", "drop", 1);
        JSSynchronousGarbageCollectForDebugging(ctx);
        {
            JSObjectRef stats = JSGetMemoryUsageStatistics(ctx);
            JSStringRef k = JSStringCreateWithUTF8CString("heapSize");
            double hs = JSValueToNumber(ctx, JSObjectGetProperty(ctx, stats, k, NULL), NULL);
            JSStringRelease(k);
            k = JSStringCreateWithUTF8CString("heapCapacity");
            double hc = JSValueToNumber(ctx, JSObjectGetProperty(ctx, stats, k, NULL), NULL);
            JSStringRelease(k);
            printf("  after JSSynchronousGarbageCollectForDebugging: heapSize=%.0f heapCapacity=%.0f\n", hs, hc);
        }
        mem("after drop + JSGarbageCollect");
        JSGlobalContextRelease(ctx);
        return 0;
    }

    if (!strcmp(mode, "timeout")) {
        int which = argc > 2 ? atoi(argv[2]) : 0; /* 0 = all, 1..3 = one sub-test */
        JSContextGroupRef group = JSContextGroupCreate();
        JSGlobalContextRef ctx = newCtx(group);
        int ok; double t0;
        if (!which || which == 1) {
        printf("== time limit 0.5s with callback (extends once), script: while(true){}\n");
        JSContextGroupSetExecutionTimeLimit(group, 0.5, shouldTerminate, (void*)group);
        t0 = nowMs();
        ok = eval(ctx, "var n = 0; while (true) { n++; }", "loop1", 0);
        printf("  returned ok=%d after %.0f ms\n", ok, nowMs() - t0);
        eval(ctx, "'context still usable, n=' + n", "after1", 0);

        }
        if (!which || which == 2) {
        printf("== time limit 0.3s, NULL callback, loop inside try/catch/finally\n");
        JSContextGroupSetExecutionTimeLimit(group, 0.3, NULL, NULL);
        t0 = nowMs();
        ok = eval(ctx, "var caught = 'no'; try { while (true) {} } catch (e) { caught = 'yes'; while (true) {} } finally { caught += '+finally'; }", "loop2", 0);
        printf("  returned ok=%d after %.0f ms\n", ok, nowMs() - t0);
        JSContextGroupClearExecutionTimeLimit(group);
        eval(ctx, "'caught=' + caught + ' (termination is not catchable by script)'", "after2", 0);

        }
        if (!which || which == 3) {
        printf("== time limit 0.3s vs a hot JIT-able function loop\n");
        JSContextGroupSetExecutionTimeLimit(group, 0.3, NULL, NULL);
        t0 = nowMs();
        ok = eval(ctx, "function hot(a) { var s = 0; for (;;) { s = (s + a) | 0; } } hot(3)", "loop3", 0);
        printf("  returned ok=%d after %.0f ms\n", ok, nowMs() - t0);
        JSContextGroupClearExecutionTimeLimit(group);
        eval(ctx, "'still alive ' + (1 + 1)", "after3", 0);
        }
        JSGlobalContextRelease(ctx);
        JSContextGroupRelease(group);
        return 0;
    }

    if (!strcmp(mode, "oom")) {
        const char* kind = argc > 2 ? argv[2] : "objects";
        const char* src =
            !strcmp(kind, "objects") ? "var a = []; try { for (;;) { a.push({x: a.length, y: [1,2,3,4]}); } } catch (e) { var n = a.length; a = null; 'caught ' + e + ' after ' + n + ' objects' }" :
            !strcmp(kind, "strings") ? "var s = 'x'; try { for (;;) { s = s + s; s.charCodeAt(0); } } catch (e) { var n = s.length; s = null; 'caught ' + e + ' at length ' + n }" :
            !strcmp(kind, "arraybuffer") ? "var a = []; try { for (;;) { a.push(new ArrayBuffer(64 << 20)); new Uint8Array(a[a.length-1]).fill(1); } } catch (e) { var n = a.length; a = null; 'caught ' + e + ' after ' + n + ' x 64MB' }" :
            "var a = []; try { for (;;) { a.push(new Float64Array(1 << 20)); } } catch (e) { var n = a.length; a = null; 'caught ' + e + ' after ' + n + ' x 8MB' }";
        int limitMB = argc > 3 ? atoi(argv[3]) : 0;
        if (limitMB) {
            /* Simulate a small device: cap this process's committed memory with a job object. */
            HANDLE job = CreateJobObjectW(NULL, NULL);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
            memset(&li, 0, sizeof(li));
            li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
            li.ProcessMemoryLimit = (SIZE_T)limitMB << 20;
            SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
            if (!AssignProcessToJobObject(job, GetCurrentProcess()))
                printf("AssignProcessToJobObject failed %lu\n", GetLastError());
        }
        JSGlobalContextRef ctx = newCtx(NULL);
        mem("before");
        printf("== oom kind=%s processCommitLimit=%d MB\n", kind, limitMB);
        int ok = eval(ctx, src, "oom", 0);
        mem("after script");
        eval(ctx, "'context still usable: ' + (6 * 7)", "after-oom", 0);
        JSGarbageCollect(ctx);
        mem("after GC");
        JSGlobalContextRelease(ctx);
        return ok ? 0 : 1;
    }

    if (!strcmp(mode, "churn")) {
        int n = argc > 2 ? atoi(argv[2]) : 100;
        mem("before JSC init");
        for (int i = 0; i < n; i++) {
            JSContextGroupRef group = JSContextGroupCreate();      /* one VM */
            JSGlobalContextRef ctx = newCtx(group);
            eval(ctx, "var o = []; for (var i = 0; i < 20000; i++) o.push({i}); Promise.resolve(1).then(v => o.push(v)); o.length", "churn", 1);
            JSGlobalContextRelease(ctx);
            JSContextGroupRelease(group);
            if (i == 0 || i == 9 || i == 49 || i == n - 1) {
                char tag[64];
                sprintf(tag, "after %d VM create/destroy", i + 1);
                mem(tag);
            }
        }
        Sleep(2000);
        mem("after 2s settle");
        printf("== same VM, %d contexts created/destroyed\n", n);
        JSContextGroupRef group = JSContextGroupCreate();
        for (int i = 0; i < n; i++) {
            JSGlobalContextRef ctx = newCtx(group);
            eval(ctx, "var o = []; for (var i = 0; i < 20000; i++) o.push({i}); o.length", "churn2", 1);
            JSGlobalContextRelease(ctx);
        }
        mem("after contexts in one VM");
        JSContextGroupRelease(group);
        Sleep(2000);
        mem("after group release + 2s");
        return 0;
    }
    printf("unknown mode %s\n", mode);
    return 2;
}
