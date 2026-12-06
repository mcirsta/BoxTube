/* Large-script probe for QuickJS-NG: compile a big (minified) script, report compile time, bytecode size,
 * engine heap and process memory; round-trip through bytecode; then try to execute it.
 * Usage: bigscript <file.js> [stack_kb=1024] [mem_limit_mb=0] [prelude.js] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <psapi.h>
#include "quickjs.h"

static void procmem(size_t *ws, size_t *priv, size_t *peakpriv) {
    PROCESS_MEMORY_COUNTERS_EX pmc; memset(&pmc, 0, sizeof pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc);
    *ws = pmc.WorkingSetSize; *priv = pmc.PrivateUsage; *peakpriv = pmc.PeakPagefileUsage;
}
static double now_ms(void) { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart * 1000.0 / (double)f.QuadPart; }
static char *read_file(const char *path, size_t *plen) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(n + 1); if (fread(b, 1, n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    b[n] = 0; fclose(f); *plen = n; return b;
}
static void dump_exc(JSContext *ctx, const char *what) {
    JSValue e = JS_GetException(ctx);
    const char *s = JS_ToCString(ctx, e);
    JSValue st = JS_GetPropertyStr(ctx, e, "stack"); const char *ss = JS_IsUndefined(st) ? NULL : JS_ToCString(ctx, st);
    printf("%s: EXCEPTION %s\n", what, s ? s : "?");
    if (ss) { printf("%.600s\n", ss); JS_FreeCString(ctx, ss); }
    if (s) JS_FreeCString(ctx, s); JS_FreeValue(ctx, st); JS_FreeValue(ctx, e);
}
static void stats(JSRuntime *rt, const char *label) {
    JSMemoryUsage mu; size_t ws, pv, pk; JS_ComputeMemoryUsage(rt, &mu); procmem(&ws, &pv, &pk);
    printf("%s: engine malloc_size=%.2f MB (bytecode funcs=%lld, code=%.2f MB, pc2line=%.2f MB, atoms=%lld, strings=%.2f MB, objects=%lld) | process WS=%.1f MB private=%.1f MB peak-private=%.1f MB\n",
           label, mu.malloc_size / 1048576.0, (long long)mu.js_func_count, mu.js_func_code_size / 1048576.0, mu.js_func_pc2line_size / 1048576.0,
           (long long)mu.atom_count, mu.str_size / 1048576.0, (long long)mu.obj_count, ws / 1048576.0, pv / 1048576.0, pk / 1048576.0);
}
int main(int argc, char **argv) {
    if (argc < 2) return 99;
    size_t stack_kb = argc > 2 ? atoi(argv[2]) : 1024, lim_mb = argc > 3 ? atoi(argv[3]) : 0;
    size_t len; char *src = read_file(argv[1], &len); if (!src) { printf("cannot read\n"); return 98; }
    JSRuntime *rt = JS_NewRuntime(); JS_SetMaxStackSize(rt, stack_kb * 1024); if (lim_mb) JS_SetMemoryLimit(rt, lim_mb * 1048576);
    JSContext *ctx = JS_NewContext(rt);
    printf("file %s: %zu bytes; JS stack limit %zu KB; memory limit %zu MB; sizeof(void*)=%d\n", argv[1], len, stack_kb, lim_mb, (int)sizeof(void *));
    stats(rt, "idle");
    if (argc > 4) { size_t pl; char *p = read_file(argv[4], &pl); if (p) { JSValue r = JS_Eval(ctx, p, pl, argv[4], JS_EVAL_TYPE_GLOBAL); if (JS_IsException(r)) dump_exc(ctx, "prelude"); JS_FreeValue(ctx, r); free(p); } }

    double t0 = now_ms();
    JSValue fn = JS_Eval(ctx, src, len, "big.js", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    double t1 = now_ms();
    if (JS_IsException(fn)) { dump_exc(ctx, "compile"); return 1; }
    printf("compile: OK in %.1f ms (%.2f MB/s)\n", t1 - t0, len / 1048576.0 / ((t1 - t0) / 1000.0));
    stats(rt, "after compile");

    size_t n1 = 0, n2 = 0;
    t0 = now_ms(); uint8_t *bc = JS_WriteObject(ctx, &n1, fn, JS_WRITE_OBJ_BYTECODE); t1 = now_ms();
    uint8_t *bc2 = JS_WriteObject(ctx, &n2, fn, JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE | JS_WRITE_OBJ_STRIP_DEBUG);
    printf("bytecode: %zu bytes (%.2fx source) written in %.1f ms; stripped (no source/debug): %zu bytes (%.2fx)\n", n1, (double)n1 / len, t1 - t0, n2, (double)n2 / len);
    JS_FreeValue(ctx, fn);
    if (bc2) js_free(ctx, bc2);
    if (!bc) { dump_exc(ctx, "write"); return 2; }

    /* load in a fresh runtime, as a cold start with a warm cache would */
    uint8_t *copy = malloc(n1); memcpy(copy, bc, n1); js_free(ctx, bc);
    JS_FreeContext(ctx); JS_FreeRuntime(rt); free(src);
    rt = JS_NewRuntime(); JS_SetMaxStackSize(rt, stack_kb * 1024); if (lim_mb) JS_SetMemoryLimit(rt, lim_mb * 1048576);
    ctx = JS_NewContext(rt);
    if (argc > 4) { size_t pl; char *p = read_file(argv[4], &pl); if (p) { JSValue r = JS_Eval(ctx, p, pl, argv[4], JS_EVAL_TYPE_GLOBAL); if (JS_IsException(r)) dump_exc(ctx, "prelude"); JS_FreeValue(ctx, r); free(p); } }
    t0 = now_ms(); JSValue obj = JS_ReadObject(ctx, copy, n1, JS_READ_OBJ_BYTECODE); t1 = now_ms();
    free(copy);
    if (JS_IsException(obj)) { dump_exc(ctx, "read"); return 3; }
    printf("bytecode load (fresh runtime): OK in %.1f ms\n", t1 - t0);
    stats(rt, "after bytecode load");

    t0 = now_ms(); JSValue r = JS_EvalFunction(ctx, obj); t1 = now_ms();
    if (JS_IsException(r)) dump_exc(ctx, "execute"); else printf("execute: completed without exception in %.1f ms\n", t1 - t0);
    JS_FreeValue(ctx, r);
    JSContext *c2; int jobs = 0; while (JS_ExecutePendingJob(rt, &c2) > 0) jobs++;
    printf("jobs run after execute: %d (%.1f ms total)\n", jobs, now_ms() - t0);
    stats(rt, "after execute");
    JS_FreeContext(ctx); JS_FreeRuntime(rt);
    return 0;
}
