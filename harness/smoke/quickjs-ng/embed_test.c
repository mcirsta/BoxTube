/* QuickJS-NG embedding proof: links against qjs.lib only (no quickjs-libc, no qjs shell).
 * Usage: embed_test <script.js> <bytecode-cache-file>
 * Prints "[n] PASS/FAIL ..." per item; exit code = number of failures. */
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <stdint.h>
#include <windows.h>
#include <psapi.h>
#include "quickjs.h"

static int failures;
#define CHECK(n, cond, ...) do { int c_ = (cond); if (!c_) failures++; \
    printf("[%s] %s ", n, c_ ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); fflush(stdout); } while (0)

static void procmem(size_t *ws, size_t *priv) {
    PROCESS_MEMORY_COUNTERS_EX pmc; memset(&pmc, 0, sizeof pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc);
    *ws = pmc.WorkingSetSize; *priv = pmc.PrivateUsage;
}
static double now_ms(void) {
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}
static char *read_file(const char *path, size_t *plen) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(n + 1); if (fread(b, 1, n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    b[n] = 0; fclose(f); *plen = n; return b;   /* JS_Eval needs a trailing NUL */
}

/* --- native callbacks --- */
static int host_log_calls;
static JSValue host_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    for (int i = 0; i < argc; i++) {
        const char *s = JS_ToCString(ctx, argv[i]);
        if (!s) return JS_EXCEPTION;
        printf("    host_log: %s\n", s);
        JS_FreeCString(ctx, s);
    }
    host_log_calls++;
    return JS_UNDEFINED;
}
static JSValue host_add(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    int32_t a, b;
    if (JS_ToInt32(ctx, &a, argv[0]) || JS_ToInt32(ctx, &b, argv[1])) return JS_EXCEPTION;
    return JS_NewInt32(ctx, a + b);
}
static JSContext *new_ctx(JSRuntime *rt) {
    JSContext *ctx = JS_NewContext(rt);
    JSValue g = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, g, "host_log", JS_NewCFunction(ctx, host_log, "host_log", 1));
    JS_SetPropertyStr(ctx, g, "host_add", JS_NewCFunction(ctx, host_add, "host_add", 2));
    JS_FreeValue(ctx, g);
    return ctx;
}
/* returns malloc'd string of exception ("name: message"), clears it */
static char *take_exception(JSContext *ctx, int *uncatchable) {
    JSValue e = JS_GetException(ctx);
    if (uncatchable) *uncatchable = JS_IsUncatchableError(e);
    const char *s = JS_ToCString(ctx, e);
    char *r = _strdup(s ? s : "<exception not convertible to string>");
    if (s) JS_FreeCString(ctx, s); else JS_FreeValue(ctx, JS_GetException(ctx));
    JS_FreeValue(ctx, e);
    return r;
}
static int pump_jobs(JSRuntime *rt) {
    JSContext *c; int n = 0, r;
    while ((r = JS_ExecutePendingJob(rt, &c)) > 0) n++;
    return r < 0 ? -1 : n;
}
static JSValue eval_str(JSContext *ctx, const char *src) {
    return JS_Eval(ctx, src, strlen(src), "<inline>", JS_EVAL_TYPE_GLOBAL);
}

/* --- counting allocator for exact leak accounting (JS_NewRuntime2) --- */
static long long live_blocks, live_bytes, peak_bytes, total_allocs;
static void acct(void *p, int sign) { if (!p) return; size_t n = _msize(p); live_blocks += sign; live_bytes += sign * (long long)n;
    if (sign > 0) { total_allocs++; if (live_bytes > peak_bytes) peak_bytes = live_bytes; } }
static void *c_calloc(void *o, size_t c, size_t n) { void *p = calloc(c, n); acct(p, 1); return p; }
static void *c_malloc(void *o, size_t n) { void *p = malloc(n); acct(p, 1); return p; }
static void c_free(void *o, void *p) { acct(p, -1); free(p); }
static void *c_realloc(void *o, void *p, size_t n) { if (!p) return c_malloc(o, n); if (!n) { c_free(o, p); return NULL; }
    size_t old = _msize(p); void *q = realloc(p, n); if (q) { live_bytes += (long long)_msize(q) - (long long)old; if (live_bytes > peak_bytes) peak_bytes = live_bytes; } return q; }
static size_t c_usable(const void *p) { return _msize((void *)p); }
static const JSMallocFunctions counting_mf = { c_calloc, c_malloc, c_free, c_realloc, c_usable };

/* --- interrupt handler --- */
static double deadline_ms; static int interrupt_polls;
static int on_interrupt(JSContext *ctx, void *opaque) {
    interrupt_polls++;
    return now_ms() > deadline_ms;   /* non-zero => throw uncatchable "interrupted" */
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: embed_test script.js cache.bin\n"); return 99; }
    const char *script_path = argv[1], *cache_path = argv[2];
    size_t ws0, pv0, ws1, pv1;
    printf("QuickJS-NG %s, sizeof(void*)=%d, sizeof(JSValue)=%d, JS_NAN_BOXING=%d\n", JS_GetVersion(),
           (int)sizeof(void *), (int)sizeof(JSValue),
#if defined(JS_NAN_BOXING) && JS_NAN_BOXING
           1
#else
           0
#endif
    );

    /* ---- 6b. runtime-init memory (measured first, on a pristine process) ---- */
    procmem(&ws0, &pv0);
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = new_ctx(rt);
    procmem(&ws1, &pv1);
    JSMemoryUsage mu; JS_ComputeMemoryUsage(rt, &mu);
    printf("[init-mem] process before runtime: WS=%zu KB private=%zu KB; idle runtime+context: WS=%zu KB private=%zu KB "
           "(delta WS=%+lld KB private=%+lld KB); engine malloc_size=%lld bytes in %lld blocks\n",
           ws0 / 1024, pv0 / 1024, ws1 / 1024, pv1 / 1024, ((long long)ws1 - (long long)ws0) / 1024,
           ((long long)pv1 - (long long)pv0) / 1024, (long long)mu.malloc_size, (long long)mu.malloc_count);

    /* ---- 1+2+3. eval file from disk, native callback, pump jobs ---- */
    size_t len; char *src = read_file(script_path, &len);
    if (!src) { printf("cannot read %s\n", script_path); return 98; }
    JSValue v = JS_Eval(ctx, src, len, script_path, JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(v)) { char *e = take_exception(ctx, NULL); CHECK("1 eval-file", 0, "exception %s", e); free(e); }
    else { const char *s = JS_ToCString(ctx, v); CHECK("1 eval-file", s && !strcmp(s, "script result fib(20)=6765"), "completion value: %s", s); JS_FreeCString(ctx, s); }
    JS_FreeValue(ctx, v);
    CHECK("2 native-callback", host_log_calls == 1, "host_log called %d time(s) during sync eval", host_log_calls);
    int pending_before = JS_IsJobPending(rt);
    int jobs = pump_jobs(rt);
    v = eval_str(ctx, "log.join(',')");
    { const char *s = JS_ToCString(ctx, v);
      CHECK("3 pump-jobs", pending_before && jobs > 0 && !JS_IsJobPending(rt) && host_log_calls == 2 && s && !strcmp(s, "sync,then1:1,await,then2:2"),
            "JS_IsJobPending before=%d, jobs executed=%d, log=%s", pending_before, jobs, s);
      JS_FreeCString(ctx, s); }
    JS_FreeValue(ctx, v);

    /* ---- 8. heap statistics ---- */
    JS_ComputeMemoryUsage(rt, &mu);
    CHECK("8 heap-stats", mu.malloc_size > 0 && mu.obj_count > 0,
          "malloc_size=%lld malloc_count=%lld memory_used_size=%lld malloc_limit=%lld atoms=%lld strings=%lld objects=%lld shapes=%lld js_funcs=%lld bytecode=%lld",
          (long long)mu.malloc_size, (long long)mu.malloc_count, (long long)mu.memory_used_size, (long long)mu.malloc_limit, (long long)mu.atom_count,
          (long long)mu.str_count, (long long)mu.obj_count, (long long)mu.shape_count, (long long)mu.js_func_count, (long long)mu.js_func_code_size);

    /* ---- 7. bytecode cache: compile -> write file -> (fresh runtime) read file -> run ---- */
    {
        double t0 = now_ms();
        JSValue fn = JS_Eval(ctx, src, len, script_path, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
        double t1 = now_ms();
        size_t bc_len = 0; uint8_t *bc = JS_IsException(fn) ? NULL : JS_WriteObject(ctx, &bc_len, fn, JS_WRITE_OBJ_BYTECODE);
        JS_FreeValue(ctx, fn);
        int wrote = 0;
        if (bc) { FILE *f = fopen(cache_path, "wb"); if (f) { wrote = fwrite(bc, 1, bc_len, f) == bc_len; fclose(f); } js_free(ctx, bc); }
        CHECK("7a bytecode-write", wrote, "source %zu bytes -> bytecode %zu bytes at %s (compile %.2f ms)", len, bc_len, cache_path, t1 - t0);

        JSRuntime *rt2 = JS_NewRuntime(); JSContext *ctx2 = new_ctx(rt2);
        size_t blen = 0; char *bbuf = read_file(cache_path, &blen);
        double t2 = now_ms();
        JSValue obj = bbuf ? JS_ReadObject(ctx2, (const uint8_t *)bbuf, blen, JS_READ_OBJ_BYTECODE) : JS_EXCEPTION;
        double t3 = now_ms();
        int calls0 = host_log_calls;
        JSValue r = JS_IsException(obj) ? JS_EXCEPTION : JS_EvalFunction(ctx2, obj);   /* consumes obj */
        pump_jobs(rt2);
        if (JS_IsException(r)) { char *e = take_exception(ctx2, NULL); CHECK("7b bytecode-load", 0, "exception %s", e); free(e); }
        else { const char *s = JS_ToCString(ctx2, r);
               CHECK("7b bytecode-load", s && !strcmp(s, "script result fib(20)=6765") && host_log_calls == calls0 + 2,
                     "loaded %zu bytes in fresh runtime (JS_ReadObject %.3f ms), result: %s", blen, t3 - t2, s);
               JS_FreeCString(ctx2, s); }
        JS_FreeValue(ctx2, r);
        /* corrupted cache must be rejected, not crash */
        if (bbuf && blen > 8) { bbuf[0] ^= 0x55;
            JSValue bad = JS_ReadObject(ctx2, (const uint8_t *)bbuf, blen, JS_READ_OBJ_BYTECODE);
            int exc = JS_IsException(bad); char *e = exc ? take_exception(ctx2, NULL) : _strdup("(no exception)");
            CHECK("7c bytecode-version-check", exc, "corrupted first byte (version) -> %s", e); free(e); JS_FreeValue(ctx2, bad); }
        free(bbuf);
        JS_FreeContext(ctx2); JS_FreeRuntime(rt2);
    }
    free(src);

    /* ---- 5. stack limit ---- */
    {
        const char *rec = "var depth=0; function rec(){ depth++; rec(); } var err=''; try { rec(); } catch(e) { err=String(e); } depth + ' ' + err";
        size_t limits[] = { 256 * 1024, 1024 * 1024, 4 * 1024 * 1024 };
        for (int i = 0; i < 3; i++) {
            JS_SetMaxStackSize(rt, limits[i]);
            v = eval_str(ctx, rec);
            const char *s = JS_ToCString(ctx, v);
            CHECK("5 stack-limit", s && strstr(s, "RangeError"), "JS_SetMaxStackSize(%zu KB) -> depth/err: %s", limits[i] / 1024, s ? s : "(exception)");
            if (s) JS_FreeCString(ctx, s); else { char *e = take_exception(ctx, NULL); printf("    %s\n", e); free(e); }
            JS_FreeValue(ctx, v);
        }
        /* uncaught overflow surfaces as a normal exception to the host */
        JS_SetMaxStackSize(rt, 256 * 1024);
        v = eval_str(ctx, "(function f(){ return f() + 1; })()");
        int exc = JS_IsException(v); char *e = exc ? take_exception(ctx, NULL) : _strdup("(none)");
        CHECK("5 stack-limit-uncaught", exc && strstr(e, "RangeError"), "host sees: %s", e); free(e); JS_FreeValue(ctx, v);
        JS_SetMaxStackSize(rt, 1024 * 1024);
    }

    /* ---- 6. interrupt while(true){} ---- */
    {
        JS_SetInterruptHandler(rt, on_interrupt, NULL);
        interrupt_polls = 0; deadline_ms = now_ms() + 250;
        double t0 = now_ms();
        v = eval_str(ctx, "var spins=0; try { while(true){ spins++; } } catch(e) { host_log('BUG: JS caught the interrupt'); } 'not reached'");
        double t1 = now_ms();
        int unc = 0, exc = JS_IsException(v); char *e = exc ? take_exception(ctx, &unc) : _strdup("(none)");
        CHECK("6 interrupt", exc && unc && t1 - t0 >= 240 && t1 - t0 < 2000,
              "while(true){} stopped after %.0f ms (deadline 250), handler polled %d times, exception: %s, JS_IsUncatchableError=%d", t1 - t0, interrupt_polls, e, unc);
        free(e); JS_FreeValue(ctx, v);
        JS_SetInterruptHandler(rt, NULL, NULL);
        v = eval_str(ctx, "spins > 0 ? 'runtime usable after interrupt, spins=' + spins : 'bad'");
        const char *s = JS_ToCString(ctx, v); CHECK("6 interrupt-recover", s && strstr(s, "usable"), "%s", s ? s : "(exception)"); if (s) JS_FreeCString(ctx, s); JS_FreeValue(ctx, v);
        /* also interrupts a runaway promise-job chain / regex? check tight job loop */
        JS_SetInterruptHandler(rt, on_interrupt, NULL);
        deadline_ms = now_ms() + 100; t0 = now_ms();
        v = eval_str(ctx, "/^(a+)+$/.test('a'.repeat(40) + 'b')");   /* catastrophic backtracking */
        t1 = now_ms(); exc = JS_IsException(v); e = exc ? take_exception(ctx, &unc) : _strdup("(completed)");
        CHECK("6 interrupt-regex", exc && t1 - t0 < 2000, "catastrophic regex stopped after %.0f ms: %s", t1 - t0, e); free(e); JS_FreeValue(ctx, v);
        JS_SetInterruptHandler(rt, NULL, NULL);
    }
    JS_FreeContext(ctx); JS_FreeRuntime(rt);

    /* ---- 4. memory limit -> clean OOM ---- */
    {
        rt = JS_NewRuntime(); JS_SetMemoryLimit(rt, 16 * 1024 * 1024); ctx = new_ctx(rt);
        size_t wsa, pva, wsb, pvb; procmem(&wsa, &pva);
        /* (a) JS try/catch around the allocation loop: in QuickJS-NG, engine-thrown InternalError ("out of memory",
           "interrupted") is flagged uncatchable, so the catch block must NOT run and the host gets the exception. */
        v = eval_str(ctx, "var keep=[], jsCaught=false; try { for(;;) keep.push(new Uint8Array(65536).fill(1), 'x'.repeat(50000) + keep.length); } catch(e) { jsCaught=true; } 'completed'");
        procmem(&wsb, &pvb);
        JS_ComputeMemoryUsage(rt, &mu);
        { int unc = 0, exc = JS_IsException(v); char *e = exc ? take_exception(ctx, &unc) : _strdup("(none - JS completed)");
          JSValue k = eval_str(ctx, "keep.length + ' allocations kept, jsCaught=' + jsCaught"); const char *ks = JS_ToCString(ctx, k);
          CHECK("4a oom-clean-exception", exc && strstr(e, "out of memory") && ks && strstr(ks, "jsCaught=false"),
                "limit 16 MB: JS_Eval returned exception '%s' (JS_IsUncatchableError=%d), %s; process private grew %lld KB; malloc_size %lld / limit %lld",
                e, unc, ks ? ks : "?", ((long long)pvb - (long long)pva) / 1024, (long long)mu.malloc_size, (long long)mu.malloc_limit);
          if (ks) JS_FreeCString(ctx, ks); JS_FreeValue(ctx, k); free(e); }
        JS_FreeValue(ctx, v);
        v = eval_str(ctx, "keep = null"); JS_FreeValue(ctx, v);
        /* (b) uncaught: host sees an exception from JS_Eval */
        v = eval_str(ctx, "var keep2=[]; for(;;) keep2.push(new Array(1000).fill(keep2.length));");
        int exc = JS_IsException(v); char *e = exc ? take_exception(ctx, NULL) : _strdup("(none)");
        CHECK("4b oom-to-host", exc && strstr(e, "out of memory"), "host sees: %s", e); free(e); JS_FreeValue(ctx, v);
        /* (c) recover */
        v = eval_str(ctx, "keep2 = null; 'x'.repeat(1000).length");
        int32_t n = 0; JS_ToInt32(ctx, &n, v); JS_FreeValue(ctx, v);
        JS_RunGC(rt); JS_ComputeMemoryUsage(rt, &mu);
        CHECK("4c oom-recover", n == 1000, "runtime usable after OOM; malloc_size after GC = %lld bytes", (long long)mu.malloc_size);
        /* (d) a single huge allocation */
        v = eval_str(ctx, "new ArrayBuffer(64*1024*1024)");
        exc = JS_IsException(v); e = exc ? take_exception(ctx, NULL) : _strdup("(none)");
        CHECK("4d oom-big-alloc", exc, "64 MB ArrayBuffer under 16 MB limit -> %s", e); free(e); JS_FreeValue(ctx, v);
        JS_FreeContext(ctx); JS_FreeRuntime(rt);
    }

    /* ---- 9. create/destroy runtime N times (default 100; argv[3] overrides) ---- */
    {
        const char *work = "var o={}; for (var i=0;i<20000;i++) o['k'+i]=[i,{a:i},'s'+i]; var p=Promise.resolve(1).then(x=>x+1); JSON.stringify(o).length";
        int N = argc > 3 ? atoi(argv[3]) : 100;
        size_t *ws = calloc(N + 1, sizeof *ws), *pv = calloc(N + 1, sizeof *pv);
        procmem(&ws[0], &pv[0]);
        int okc = 0; double t0 = now_ms();
        for (int i = 1; i <= N; i++) {
            JSRuntime *r = JS_NewRuntime2(&counting_mf, NULL); JSContext *c = new_ctx(r);
            JSValue x = eval_str(c, work); int32_t n = 0; JS_ToInt32(c, &n, x); JS_FreeValue(c, x);
            pump_jobs(r); if (n > 100000) okc++;
            JS_FreeContext(c); JS_FreeRuntime(r);
            procmem(&ws[i], &pv[i]);
        }
        double t1 = now_ms();
        size_t pmax = 0; for (int i = N / 2; i <= N; i++) if (pv[i] > pmax) pmax = pv[i];
        size_t pmax1 = 0; for (int i = 1; i <= N / 2; i++) if (pv[i] > pmax1) pmax1 = pv[i];
        int idx[] = { 0, 1, 2, N / 10, N / 4, N / 2, 3 * N / 4, N };
        printf("    cycle "); for (int i = 0; i < 8; i++) printf("%7d", idx[i]); printf("\n    WS KB "); for (int i = 0; i < 8; i++) printf("%7zu", ws[idx[i]] / 1024);
        printf("\n    PB KB "); for (int i = 0; i < 8; i++) printf("%7zu", pv[idx[i]] / 1024); printf("\n");
        CHECK("9 create-destroy", okc == N && live_blocks == 0 && live_bytes == 0,
              "%d/%d cycles ok (%.1f ms/cycle); before: WS=%zu KB private=%zu KB; after: WS=%zu KB private=%zu KB; max private in 1st half=%zu KB, 2nd half=%zu KB; "
              "engine allocator: %lld allocations total, peak %lld bytes live per cycle, outstanding after last JS_FreeRuntime: %lld blocks / %lld bytes",
              okc, N, (t1 - t0) / N, ws[0]/1024, pv[0]/1024, ws[N]/1024, pv[N]/1024, pmax1 / 1024, pmax / 1024, total_allocs, peak_bytes, live_blocks, live_bytes);
    }
    printf("EMBED RESULT: %s (%d failure(s))\n", failures ? "FAIL" : "ALL PASS", failures);
    return failures;
}
