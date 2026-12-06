# QuickJS-NG — build and embedding notes (Windows native phase)

Date: 2026-12-06. Host: Windows 10 LTSC 19044, MSVC 19.51.36260 (VS 18 BuildTools), clang-cl 22.1.3 (VS-bundled), CMake 4.3 + Ninja.
The machine was shared with other engine builds while measuring, so all timings are indicative (noise of +/-50% was observed).

Legend: **[RUN]** = verified by running on this machine. **[SRC]** = read from the source at the pinned commit, not exercised. **[INFER]** = my inference.

## 1. Source

| | |
|---|---|
| Repo | https://github.com/quickjs-ng/quickjs (NOT Bellard upstream) |
| Release tag used | `v0.18.0` (latest tag by version sort of `git ls-remote --tags`) |
| Commit | `d7215b0ad3fc2c562e8317fd9bca058fd4863804` (2026-11-01, "Set version to 0.18.0") |
| master at time of clone | `6ec23107805f2bec02cd06d70eceee037c6095b9` (2026-12-03, `v0.18.0-57-g6ec2310`) — not built |
| Checkout | `C:\proj\BoxTube\engines\quickjs-ng` (unmodified, no patches) |

## 2. Builds [RUN]

Script: `C:\proj\BoxTube\scripts\build-quickjs-ng-win.cmd [x86|x64] [clang|msvc] [clean]` (defaults `x86 clang`; self-contained, calls vcvarsall itself; clones the tag if the checkout is missing).
Output: `C:\proj\BoxTube\build\quickjs-ng\<arch>-<compiler>\`.

All four configurations configure, build with zero errors and pass both test programs:

| Config | Compiler | Build | smoke.js (30 checks) | embed_test (20 checks) |
|---|---|---|---|---|
| **x86-clang** (i686, chosen) | clang-cl 22.1.3 `-m32` | OK | ALL PASS | ALL PASS |
| x86-msvc (i686) | cl 19.51 | OK (1 suspicious warning, below) | ALL PASS | ALL PASS |
| x64-clang | clang-cl 22.1.3 `-m64` | OK | ALL PASS | ALL PASS |
| x64-msvc | cl 19.51 | OK | ALL PASS | ALL PASS |

CMake invocation (identical for all, only compiler/`-m32` differ):

```
cmake -S engines\quickjs-ng -B build\quickjs-ng\x86-clang -G Ninja -DCMAKE_BUILD_TYPE=Release
      -DCMAKE_C_COMPILER=clang-cl "-DCMAKE_C_FLAGS=-m32"
      -DBUILD_SHARED_LIBS=OFF -DQJS_BUILD_LIBC=OFF -DQJS_BUILD_EXAMPLES=OFF
cmake --build build\quickjs-ng\x86-clang --target qjs qjs_exe qjsc
```

Effective compile flags (from `build.ninja`): `-m32 /MD /O2 /Ob2 /DNDEBUG /std:c11` plus project warning flags and `/experimental:c11atomics` (used by MSVC, ignored by clang-cl; the project's `-funsigned-char` probe is not accepted by either Windows compiler, so `char` is signed here);
defines `-DQUICKJS_NG_BUILD -DWIN32_LEAN_AND_MEAN -D_GNU_SOURCE -D_WIN32_WINNT=0x0601`; exe link `/STACK:8388608` (project sets an 8 MB native stack on Windows).
Dynamic UCRT (`/MD`). No LTO, no PDB. Library sources are only `quickjs.c libregexp.c libunicode.c dtoa.c`; `quickjs-libc.c` (std/os modules, timers, file I/O) is a separate `qjs-libc.lib` used only by the shell.

### Why clang-cl -m32 for i686

- Both work; performance is within measurement noise (`logs\quickjs-ng-bench.log`, best-of-3 totals: x86-clang 7754 ms, x86-msvc 9847 ms, x64-clang 7995 ms, x64-msvc 9522 ms — machine was loaded, do not read more into it than "same ballpark").
- Interpreter stack frames are smaller with clang: with the default 1 MB JS stack limit, plain recursion reaches **1817 frames (x86-clang) vs 1210 (x86-msvc)**, 988 (x64-clang), **213 (x64-msvc)** [RUN, smoke log].
- x86 MSVC emits `cutils.h(280): warning C4013: '_BitScanForward64' undefined; assuming extern returning int` — `ctz64()` uses a 64-bit-only intrinsic under `_MSC_VER && !__clang__`. It links only because `ctz64` is currently unreferenced (I grepped: no callers in the 4 library sources). Latent breakage on x86 MSVC; clang-cl takes the `__builtin_ctzll` path instead.
- clang is the same compiler family as the eventual ARM32 Linux/Apple toolchains (same `__builtin_*`/`__atomic` code paths).
- Cost: clang binaries are larger (qjs.exe 1,045,504 vs 788,480 bytes).

Build noise: clang-cl prints ~1200 warnings because CMake's `-Wall` means `-Weverything` for clang-cl, plus `argument unused: '/experimental:c11atomics'`. Harmless.

### Failures

None for the builds. i686 did not fail with either compiler. Things that looked like failures and their cause are in section 5.

## 3. Sizes [RUN]

Release, no debug info (MSVC-style toolchains keep symbols out of the PE, so these are already "stripped"). Bytes.

| File | x86-clang | x86-msvc | x64-clang | x64-msvc |
|---|---|---|---|---|
| `qjs.lib` (static lib, engine only) | 1,638,482 | 1,724,710 | 2,028,366 | 2,909,314 |
| `qjs-libc.lib` (shell-only std/os) | 121,352 | 148,772 | 153,390 | 231,822 |
| `qjs.exe` (shell: engine + libc + embedded REPL bytecode) | 1,045,504 | 788,480 | 1,212,416 | 1,141,760 |
| `embed_test.exe` (engine linked into a ~300-line C host, /MD) | 971,264 | 721,408 | 1,124,864 | 1,050,112 |

`embed_test.exe` is the best proxy for the engine's linked code+data footprint: roughly **0.7–1.0 MB on i686** (includes all Unicode tables, RegExp, BigInt, Proxy, typed arrays, Atomics, parser). The `.lib` size is an archive of COFF objects and overstates it. Not tried: `/O1`/`-Os` (would shrink further).

## 4. Memory [RUN]

Measured in-process with `GetProcessMemoryInfo` (`WorkingSetSize`, `PrivateUsage`) by `embed_test.exe`; logs `logs\quickjs-ng-embed-<cfg>.log`.

Idle runtime (`JS_NewRuntime` + `JS_NewContext` with all intrinsics + 2 native functions, nothing evaluated):

| | x86-clang | x86-msvc | x64-clang | x64-msvc |
|---|---|---|---|---|
| Process before runtime: private / WS (KB) | 832 / 3892 | 828 / 3876 | 592 / 2928 | 592 / 2932 |
| Process with idle runtime: private / WS (KB) | **980 / 4256** | 972 / 4224 | 752 / 3324 | 752 / 3336 |
| Delta private / WS (KB) | **+148 / +364** | +144 / +348 | +160 / +396 | +160 / +404 |
| Engine-reported `malloc_size` | **70,580 B** | 70,580 B | 97,800 B | 97,800 B |

So an idle runtime costs ~70 KB of engine heap and ~150 KB private bytes on i686. `sizeof(JSValue)` is 8 on 32-bit (NaN-boxing) and 16 on 64-bit.

Create/destroy 100 runtimes (each builds 20,000-key object graph ~6.5 MB live, a promise job, JSON.stringify; x86-clang):

```
cycle       0      1      2     10     25     50     75    100
WS KB    9252   9116   9228   9716   9800   9912   9912   9772
PB KB    5556   5388   5636   6804   6324   6936   6648   6224
before: WS=9556 KB private=5912 KB; after: WS=9836 KB private=6280 KB   (final clean-build run)
engine allocator: outstanding after last JS_FreeRuntime: 0 blocks / 0 bytes
```

- The "before" figure is taken after the earlier test stages (incl. the 16 MB OOM test), so it already contains CRT-heap retention.
- Exact leak accounting was done with a counting allocator passed to `JS_NewRuntime2`: **0 blocks / 0 bytes outstanding** after every config's 100 cycles. Process private bytes wander by 1–2 MB (Windows heap retention), with no monotonic trend; a 1000-cycle run on x86-clang ended at private 13.5 MB after oscillating between 6.6 and 14 MB (0 bytes outstanding in the engine) — that is CRT/NT heap behaviour, not an engine leak, but on the 256 MB target a custom allocator/arena per runtime would make teardown deterministic.
- v0.18 has its own small-block arena allocator inside the engine: the host allocator saw only ~1,226 calls per cycle for ~141k JS allocations. Consequence: `JSMallocFunctions` hooks see arenas, not individual objects.

### Real YouTube player JS (fixtures, read-only) [RUN]

`bigscript.exe <file>`: compile only, serialize, reload in a fresh runtime, then attempt to run. Log: `logs\quickjs-ng-bigscript.log`. x86-clang, default 1 MB JS stack:

| Fixture | Source | Compile | Engine heap after compile | Peak process private | Bytecode (with source+debug / stripped) | Bytecode load |
|---|---|---|---|---|---|---|
| player-05692067-main.js | 3,123,727 B | 390–520 ms | 13.39 MB | 34–35 MB | 9,997,601 / 3,100,727 B | 27–29 ms |
| player-05692067-tcl.js | 3,352,979 B | 572 ms | 14.13 MB | 36.7 MB | 10,799,783 / 3,407,847 B | 36 ms |
| player-05692067-tv.js | 2,652,442 B | 421 ms | 11.90 MB | 31.8 MB | 8,826,783 / 2,622,501 B | 24 ms |
| player-05692067-tv_es6.js | 2,420,700 B | 415 ms | 11.92 MB | 30.8 MB | 8,914,338 / 2,602,098 B | 24 ms |
| botguard-interpreter.js | 64,435 B | 1.4 ms | 0.19 MB | 1.2 MB | 129,358 / 64,383 B | 0.2 ms |

(All 10 player variants + the BotGuard interpreter compile without a syntax error on i686; the other five are in the log and look the same.)

- **Every fixture parses and compiles.** Execution then stops at `ReferenceError: document is not defined` (players) / `window is not defined` (BotGuard) — expected, there is no DOM shim yet. Nothing beyond the first top-level statements was executed, so **runtime behaviour of the player and of the BotGuard VM is NOT verified.**
- Loading from bytecode is ~15x faster than compiling and avoids the transient parse peak (process private after load 16 MB vs 32–35 MB peak when compiling from source).
- Unstripped bytecode is ~3.2–3.7x the source size because each function keeps its own source text for `Function.prototype.toString` (nested functions duplicate text). `JS_WRITE_OBJ_STRIP_SOURCE` brings it to ~1.0x **but then `toString()` no longer returns source** — do not strip if the scripts self-inspect (BotGuard-style integrity checks, YouTube's signature code extracted by regex are the usual suspects) [INFER].

## 5. What worked / what surprised (with evidence)

### Smoke test [RUN]
`build\quickjs-ng\x86-clang\qjs.exe -C --std harness\smoke\quickjs-ng\smoke.js` -> `SMOKE RESULT: ALL PASS` (30 PASS lines; log `logs\quickjs-ng-smoke-x86-clang.log`). Covers eval (direct, indirect), `new Function`, `Function.prototype.toString` returning exact source (function, class, arrow, `new Function` body with comments), Promise/microtask ordering, Promise.all/allSettled/any/race, regex lookbehind + named groups + sticky/dotAll/`\p{}`/matchAll/`d`/`v` flags, typed arrays/ArrayBuffer/DataView (incl. BigUint64), Proxy/Reflect, property descriptors/freeze, BigInt, deep recursion caught twice (`RangeError: Maximum call stack size exceeded`, engine healthy afterwards) plus deep JSON/RegExp/parser nesting, Date, Math.random, JSON (reviver, lone surrogates), labelled loops/blocks, getters/setters and private fields, Symbol, generators, async/await, async generators, ES2020+ syntax, WeakRef/Map/Set, atob/btoa/escape/normalize, 2 MB strings.

Also ran upstream `tests\test_language|test_closure|test_loop|test_bigint|test_bjson|test_std|test_queue_microtask.js` on both i686 shells: all exit 0 (`logs\quickjs-ng-upstream-tests.log`). `test_builtin.js` exits 1 with `ReferenceError: qjs is not defined` — it needs the `qjs` helper object that only `run-test262.c` installs (line 1712); a harness requirement, not an engine failure. test262 itself was not run.

### Two things that initially "failed" and why

1. `ReferenceError: setTimeout is not defined` with plain `qjs smoke.js`. Cause: the engine has **no timers**; `setTimeout` lives in the `os` module of quickjs-libc and is only reachable via `qjs --std` (`os.setTimeout`) or `import`. The embedder must provide timers.
2. `FAIL eval [threw ReferenceError: ev is not defined]` (a `var` created by direct `eval` not visible in the enclosing function). Cause: the `qjs` shell auto-detects file type by trying to parse as an ES module first, so the file ran as a **module = strict mode**. With `-C` (classic script) it passes. In the C API you choose explicitly (`JS_EVAL_TYPE_GLOBAL` vs `JS_EVAL_TYPE_MODULE`), so this is shell-only. Player JS must be evaluated as `JS_EVAL_TYPE_GLOBAL` (sloppy).

### Embedding test [RUN]
`build\quickjs-ng\x86-clang\embed_test.exe harness\smoke\quickjs-ng\embed_script.js build\quickjs-ng\x86-clang\embed_script.qbc` -> `EMBED RESULT: ALL PASS (0 failure(s))`. Source `harness\smoke\quickjs-ng\embed_test.c`, links only `qjs.lib` + psapi.

| Item | API | Evidence (x86-clang log excerpt) |
|---|---|---|
| Evaluate file from disk | read file yourself (buffer must be NUL-terminated), `JS_Eval(ctx, buf, len, filename, JS_EVAL_TYPE_GLOBAL)`, `JS_IsException`, `JS_GetException`, `JS_ToCString`/`JS_FreeCString`, `JS_FreeValue` | `[1 eval-file] PASS completion value: script result fib(20)=6765` |
| Native callback | `JSCFunction` signature `JSValue f(JSContext*, JSValueConst this_val, int argc, JSValueConst *argv)`; `JS_NewCFunction(ctx, f, "name", nargs)`; `JS_GetGlobalObject`; `JS_SetPropertyStr`; arg conversion `JS_ToInt32`, `JS_ToCString`; return `JS_NewInt32`/`JS_UNDEFINED`/`JS_EXCEPTION` (richer: `JS_NewCFunction2`, `JS_NewCFunctionData`, `JS_SetPropertyFunctionList`) | `host_log: script start, host_add(40,2) = 42` / `[2 native-callback] PASS` |
| Pump microtasks | `JS_IsJobPending(rt)`, `JS_ExecutePendingJob(rt, &ctx)` in a loop until it returns 0 (<0 = a job threw); enqueue your own with `JS_EnqueueJob`; unhandled rejections via `JS_SetHostPromiseRejectionTracker` | `[3 pump-jobs] PASS JS_IsJobPending before=1, jobs executed=3, log=sync,then1:1,await,then2:2` |
| Memory limit / OOM | `JS_SetMemoryLimit(rt, bytes)` (0 = unlimited); also `JS_SetGCThreshold`, `JS_RunGC` | `[4a] JS_Eval returned exception 'InternalError: out of memory' (JS_IsUncatchableError=1), 288 allocations kept, jsCaught=false; process private grew 16464 KB; malloc_size 16757284 / limit 16777216`; `[4c] runtime usable after OOM; malloc_size after GC = 71044 bytes`; `[4d] 64 MB ArrayBuffer under 16 MB limit -> InternalError: out of memory` |
| Stack limit | `JS_SetMaxStackSize(rt, bytes)` (default `JS_DEFAULT_STACK_SIZE` = 1 MB; 0 disables the check); `JS_UpdateStackTop(rt)` when the runtime is entered from another thread/fiber | `JS_SetMaxStackSize(256 KB) -> 454 RangeError...`, `1024 KB -> 1819`, `4096 KB -> 7280`; `[5 stack-limit-uncaught] host sees: RangeError: Maximum call stack size exceeded` |
| Interrupt `while(true){}` | `JS_SetInterruptHandler(rt, cb, opaque)`; in v0.18 the callback type is `int cb(JSContext *ctx, void *opaque)` (header line 1192; older docs/Bellard use `JSRuntime*`); return non-zero to abort | `[6 interrupt] while(true){} stopped after 250 ms (deadline 250), handler polled 747 times, exception: InternalError: interrupted, JS_IsUncatchableError=1`; `[6 interrupt-recover] runtime usable after interrupt`; `[6 interrupt-regex] catastrophic regex stopped after 100 ms: InternalError: interrupted` |
| Bytecode cache | compile: `JS_Eval(..., JS_EVAL_TYPE_GLOBAL \| JS_EVAL_FLAG_COMPILE_ONLY)`; serialize: `JS_WriteObject(ctx, &len, fn, JS_WRITE_OBJ_BYTECODE [\| JS_WRITE_OBJ_STRIP_SOURCE \| JS_WRITE_OBJ_STRIP_DEBUG])`, free with `js_free`; load: `JS_ReadObject(ctx, buf, len, JS_READ_OBJ_BYTECODE)`; run: `JS_EvalFunction(ctx, obj)` (consumes obj) | `[7a] source 494 bytes -> bytecode 872 bytes`; `[7b] loaded 872 bytes in fresh runtime ... result: script result fib(20)=6765`; `[7c] corrupted first byte (version) -> SyntaxError: invalid version (72 expected=29)` |
| Heap statistics | `JS_ComputeMemoryUsage(rt, &JSMemoryUsage)` (malloc_size, malloc_count, memory_used_size, atom/str/obj/shape/js_func counts and sizes), `JS_DumpMemoryUsage(FILE*, ...)` | `[8 heap-stats] malloc_size=71684 malloc_count=1108 ... atoms=596 objects=195 shapes=107 js_funcs=1` |
| Create/destroy x100 | `JS_NewRuntime`/`JS_NewRuntime2(&JSMallocFunctions, opaque)`, `JS_NewContext`, `JS_FreeContext`, `JS_FreeRuntime` | see section 4 |

Behaviour worth knowing (all [RUN] unless marked):

- **OOM and interrupt are not catchable from JS.** In v0.18 every engine-thrown `InternalError` is flagged uncatchable (`quickjs.c` ~8494/8508): a JS `try/catch` around the allocating loop did not run (`jsCaught=false`); the exception surfaces from `JS_Eval`/`JS_Call` with `JS_IsUncatchableError()==1`. The runtime stayed usable afterwards. Stack overflow is a normal catchable `RangeError`. (Bellard's QuickJS lets JS catch OOM — behaviour differs.)
- The memory limit is enforced on engine allocations (malloc_size stopped at 16,757,284 of 16,777,216); process private bytes grew by 16.4 MB, i.e. the limit tracks real memory closely.
- The interrupt handler is polled every 10,000 "ticks" (`JS_INTERRUPT_COUNTER_INIT`) at loop back-edges/calls; ~650–750 polls in 250 ms here, so keep the handler cheap (a clock read was fine). It also fires inside RegExp backtracking (`lre_check_timeout`).
- Bytecode has a version byte and is rejected on mismatch, but **there is no verifier**: the header says to enable `JS_READ_OBJ_BYTECODE` only on trusted input [SRC]. Treat the cache file as trusted local data (checksum it, key it by engine version + source hash). Bytecode is not stable across QuickJS-NG versions [SRC: version check], so the cache must be invalidated on engine upgrade. Whether a cache written on one architecture loads on another (endianness/pointer size) was not tested.
- The native C stack must be at least as large as the JS stack limit plus headroom. The project links its exes with 8 MB; an embedder that runs the engine on a 1 MB-default Windows thread or a small pthread must lower `JS_SetMaxStackSize` or enlarge the thread stack, otherwise overflow is a real crash rather than a `RangeError` [INFER from `js_check_stack_overflow`, which compares the stack pointer against `stack_top - stack_size`].

## 6. Limitations relevant to large minified browser scripts

Verified [RUN]:
- Parse/compile of all 10 current player variants (2.4–3.4 MB) and the BotGuard interpreter succeeds on i686; ~0.4–0.6 s compile, ~12–14 MB engine heap after compile, ~31–37 MB peak process private during compile. Use the bytecode cache to avoid both on warm start.
- No host environment at all in the library: `setTimeout/setInterval`, `console` (shell provides it), `TextDecoder/TextEncoder`, `structuredClone`, `fetch`, `URL`, `crypto`, `window/document/navigator` are absent (`typeof TextDecoder`, `structuredClone`, `Intl`, `WebAssembly` all printed `undefined` in the shell; `performance`, `queueMicrotask`, `atob/btoa`, `WeakRef`, `FinalizationRegistry`, `Iterator`, `Atomics`, `SharedArrayBuffer` exist). Everything DOM/timer-like must be shimmed by the embedder.
- **No `Intl`** (so `toLocaleString`, `localeCompare`, `Intl.DateTimeFormat` are non-locale-aware stubs or missing) and **no WebAssembly**.
- Default recursion depth is small: ~1800 simple frames per MB of JS stack on i686/clang (454 at 256 KB, 7280 at 4 MB). Raise with `JS_SetMaxStackSize` and a matching thread stack if obfuscated code recurses deeply.
- Pure bytecode interpreter, no JIT. Indicative on this (loaded) desktop CPU: `fib(32)` ~0.55 s on i686; expect an ARM32 set-top SoC to be several times slower. BotGuard-style VMs-in-JS and the player's signature/n-parameter transforms will run at interpreter speed.

From source [SRC] / inferred [INFER]:
- Hard limits: 65,535 local variables/arguments/closure vars per function (`JS_MAX_LOCAL_VARS`), operand stack 65,534 (`JS_STACK_SIZE_MAX`), string length 2^30-1 (`JS_STRING_LEN_MAX`), 255 capture groups per RegExp (`CAPTURE_COUNT_MAX`), atoms 2^30. Machine-generated code with giant functions or huge array/switch literals can hit the per-function limits; the fixtures here did not.
- Memory management is reference counting + cycle collector (`JS_RunGC`, threshold via `JS_SetGCThreshold`); no moving/compacting GC, so long-running sessions rely on the allocator against fragmentation.
- One runtime is single-threaded: no concurrent use of a `JSRuntime` from two threads; call `JS_UpdateStackTop` if the owning thread changes.
- Each compiled function retains its source text (needed for `toString`); that is a large share of the 13 MB post-compile heap for a 3 MB script. Stripping saves it but changes `toString` (see section 4).
- `Date` uses the C library for local time; no ICU, timezone names limited [SRC, not explored].
- Behavioural differences from V8 that anti-bot code may probe (error message texts, `Error.stack` format `    at f (file:line:col)`, `Function.prototype.toString` of native functions, property enumeration quirks, missing `Error.captureStackTrace` semantics, no `Intl`) were **not audited**.

## 7. Notes for the ARM32 Linux / Apple port

All [SRC] or [INFER] — nothing here was run on ARM.

- **NaN-boxing on 32-bit**: `quickjs.h:173` enables `JS_NAN_BOXING` when `INTPTR_MAX < INT64_MAX`. `JSValue` is a `uint64_t` (8 bytes; verified on i686: `sizeof(JSValue)=8`, x64 uses a 16-byte struct). The i686 build therefore exercises the same value representation ARM32 will use — the main reason the i686 result transfers. On AAPCS, 64-bit values are passed in even register pairs / 8-byte aligned stack slots; plain C, nothing to configure. 64-bit Apple targets (arm64, incl. arm64_32 watchOS where pointers are 32-bit — NaN-boxing would then be selected by the `INTPTR_MAX` test) use whichever branch the macro picks; arm64_32 not examined.
- **64-bit math**: no `__int128` use found in the library sources (grep), 64-bit integer ops go through `uint64_t`; on ARM32 GCC/clang emit libgcc/compiler-rt helpers (`__aeabi_uldivmod`, `__aeabi_l2d`, ...) — link the compiler runtime. BigInt and dtoa are limb-based C. Soft-float targets would be slow; build for hard-float VFP (`-mfpu=vfpv3-d16`/neon, `-mfloat-abi=hard`) [INFER].
- **Atomics**: `CONFIG_ATOMICS` is on by default (`quickjs.c:77`, via `<stdatomic.h>`); `Atomics.*` on `BigInt64Array` uses `_Atomic uint64_t`. On ARMv7-A, 64-bit atomics are lock-free via `ldrexd/strexd`; on ARMv6 and older (or `-march=armv5`) GCC calls `__atomic_*_8` and needs **`-latomic`** — CMakeLists does not add it. The i686 clang and MSVC builds both ran `Atomics.add/compareExchange` on Int32 and BigInt64 arrays correctly (`Atomics.isLockFree(8) === true`). `Atomics.wait` and the `os.Worker` plumbing use pthreads/condvars in cutils/libc; the engine-only library needs threads only for that.
- **Alignment**: bytecode/serialization reads go through `memcpy`-based `get_u16/u32/u64` helpers in `cutils.h` (no raw unaligned casts seen there), which is safe on ARM. Typed-array/DataView element access was not audited line by line. `JSString`/object headers rely on natural alignment; malloc must return 8-byte-aligned memory (default arena overhead constant `MALLOC_OVERHEAD 8`, 0 on Apple).
- **Interpreter dispatch**: `DIRECT_DISPATCH` (computed goto) is disabled when `_MSC_VER` is defined — which includes clang-cl — so **both Windows builds use the `switch` loop**; GCC/clang on Linux/macOS will use computed goto. Expect ARM/Linux interpreter speed relative to these Windows numbers to be somewhat better than a pure CPU-ratio estimate, and expect stack frame sizes (recursion depth per MB) to differ; re-measure `JS_SetMaxStackSize` vs depth on the target.
- **Stack checking** uses `__builtin_frame_address(0)` and assumes a downward-growing stack; fine on ARM. Default pthread stacks on embedded Linux/musl can be 80 KB–1 MB and Apple secondary threads default to 512 KB: create the JS thread with an explicit stack size >= JS limit + headroom.
- **x87**: `cutils.h:692` forces 53-bit x87 precision only for `__i386__ && !_MSC_VER` (GCC/clang i386 Linux). Irrelevant on ARM (VFP is IEEE double). On Windows i686 both compilers default to SSE2; double results matched expected values in the smoke test.
- **Endianness**: bytecode byte-swapping is "handled transparently" per the header (`JS_WRITE_OBJ_BSWAP` obsolete); target is little-endian ARM anyway.
- **Build system**: CMake works for cross builds; there is also a `meson.build` and a single-file amalgamation generator (`amalgam.js`) which is the easy route for an Xcode/NDK-style project. Linux needs `-lm` (and `-ldl -lpthread` as CMake adds them). `QJS_DISABLE_PARSER` exists for bytecode-only builds but removes `eval`/`new Function`, which the player needs — not usable here.
- Memory budget view for 256 MB: idle runtime ~70 KB heap; a compiled 3 MB player ~13–14 MB heap (32-bit), ~35 MB transient peak when compiling from source, ~16 MB process private when loaded from bytecode. Comfortable, with `JS_SetMemoryLimit` available as a hard cap that fails cleanly.

## 8. Files

- Build script: `C:\proj\BoxTube\scripts\build-quickjs-ng-win.cmd`
- i686 library / shell: `C:\proj\BoxTube\build\quickjs-ng\x86-clang\qjs.lib`, `...\qjs.exe` (also `x86-msvc`, `x64-clang`, `x64-msvc`)
- Tests: `C:\proj\BoxTube\harness\smoke\quickjs-ng\smoke.js`, `embed_test.c`, `embed_script.js`, `bigscript.c`, `bench.js`
- Logs: `C:\proj\BoxTube\logs\quickjs-ng-build-*.log` (full builds), `quickjs-ng-build2-*.log` (incremental + test programs), `quickjs-ng-smoke-*.log`, `quickjs-ng-embed-*.log`, `quickjs-ng-bigscript.log`, `quickjs-ng-bench.log`, `quickjs-ng-upstream-tests.log`

Reproduce:
```
cmd /c C:\proj\BoxTube\scripts\build-quickjs-ng-win.cmd x86 clang clean
C:\proj\BoxTube\build\quickjs-ng\x86-clang\qjs.exe -C --std C:\proj\BoxTube\harness\smoke\quickjs-ng\smoke.js
C:\proj\BoxTube\build\quickjs-ng\x86-clang\embed_test.exe C:\proj\BoxTube\harness\smoke\quickjs-ng\embed_script.js C:\proj\BoxTube\build\quickjs-ng\x86-clang\embed_script.qbc
C:\proj\BoxTube\build\quickjs-ng\x86-clang\bigscript.exe C:\proj\BoxTube\fixtures\2026-12-06\player-05692067-main.js
```
