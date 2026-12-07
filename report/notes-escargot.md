# Escargot (Samsung) — Windows native build + embedding notes

Date of work: 2026-12-06. Host: Windows 10 IoT Enterprise LTSC 2021 (19044), MSVC 19.51 (VS 18 BuildTools), CMake 4.3, Ninja.
Legend: **[V]** = verified by running on this machine, **[S]** = read from source (not executed), **[I]** = inferred.

## 1. Source

- Repo: https://github.com/Samsung/escargot, branch `master`
- Commit: `796179c0e91618b931983b83f59789a93e159528` (2026-12-04 19:31:14 +0900, "Create Map.prototype as an ordinary prototype object"), `RELEASE_VERSION` = v5.1.2
- Clone: `C:\proj\BoxTube\engines\escargot` (`git clone --recursive`; only `third_party/GCutil` @ 85632a49 is needed for the configs built here. `third_party/walrus` is needed for WASM, `third_party/icu` (release-78.1) only for vendored ICU on Linux/macOS/iOS. The test submodules (test262, octane, ...) are not needed and make the clone ~1.3 GB.)
- No extra tools were downloaded.

### How upstream builds on Windows [S]
`.github/workflows/es-actions.yml`, jobs `build-on-windows-x86|x64|arm64` (windows-2022 / windows-11-arm):
- x86 and arm64: `-G Ninja -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=release`, with `-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_VERSION:STRING="10.0" -DCMAKE_SYSTEM_PROCESSOR=x86`; x64: `-G "Visual Studio 17 2022"` + msbuild. Windows SDK 10.0.26100.
- Options in CI: `ENABLE_SHELL=ON ESCARGOT_BUILD_SHARED_LIBS=ON ESCARGOT_LIBICU_SUPPORT=ON ESCARGOT_WASM=ON(x86/x64) ESCARGOT_THREADING=ON ESCARGOT_TCO=ON ESCARGOT_TEST=ON ESCARGOT_SHADOWREALM=ON`.
- ICU in CI: vcpkg (`vcpkg install icu --triplet=x86-windows`, tag 2026.07.29) passed via `-DICU_ROOT=...`; ICU DLLs are copied next to the exe. (`ESCARGOT_LIBICU_SUPPORT_VENDORED` defaults ON on Windows = "vcpkg DLLs"; if vcpkg ICU is missing and the option was only defaulted, configure falls back to the runtime binder that `LoadLibrary`s the OS `icu.dll`.)
- MSVC flags come from `build/target.cmake`: `/std:c++17 /fp:strict /Zc:__cplusplus /EHs /O2 /Oy- /MP`, CRT `/MD`.
- **Upstream never builds Windows without ICU**, and never builds a static lib + shell on Windows in CI. Both paths needed/benefited from patches (below).

## 2. Builds

Script: `C:\proj\BoxTube\scripts\build-escargot-win.cmd [x86|x64] [variant]` (self-contained, loads vcvarsall itself; do not edit it while a build is running — cmd re-reads batch files).

| Variant (arg) | Out dir | Result |
|---|---|---|
| `noicu` (default) x86 | `build\escargot\x86` | **OK [V]** (with patch 0001) |
| `noicu` x64 | `build\escargot\x64` | **OK [V]** (with patch 0001) |
| `icu-dlopen` x86 | `build\escargot\x86-icu` | **OK [V]** — uses Windows' own `icu.dll` at runtime |
| `munmap` x86 | `build\escargot\x86-munmap` | **OK [V]** — experiment: bdwgc with `USE_MUNMAP` |
| `noicu-nothread` x86 | `build\escargot\x86-nothread` | **OK [V]** — smoke 25/3, but `SharedArrayBuffer`/`Atomics` become undefined |
| `codecache` x86 | — | **FAILS [V]**: `src\codecache/CodeCache.h(28): fatal error C1189: #error: "Code Cache does not support OS other than POSIX"` (log: `logs\escargot-build-x86-codecache-ON-fail.log`) |

Compiler: MSVC `cl` 19.51 for both arches (x86 via the `x64_x86` cross tools). clang-cl was not tried (MSVC worked; clang-cl is supported by the CMake files [S]).

### 2.1 Option set used (primary `noicu` config)
```
-G Ninja -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_VERSION:STRING=10.0 -DCMAKE_SYSTEM_PROCESSOR=x86|x64
-DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Release
-DESCARGOT_ENABLE_SHELL=ON -DESCARGOT_BUILD_SHARED_LIBS=OFF        (static escargot.lib + escargot.exe)
-DESCARGOT_LIBICU_SUPPORT=OFF -DESCARGOT_TEMPORAL=OFF               (Temporal hard-requires ICU)
-DESCARGOT_THREADING=ON                                             (SharedArrayBuffer/Atomics; upstream default)
-DESCARGOT_WASM=OFF -DESCARGOT_CODE_CACHE=OFF -DESCARGOT_DEBUGGER=OFF
-DESCARGOT_TCO=ON -DESCARGOT_SHADOWREALM=OFF -DESCARGOT_TEST=OFF -DESCARGOT_NAPI=OFF
```
Resulting defines [V, from build.ninja]: `-DENABLE_COMPRESSIBLE_STRING -DENABLE_REGEXP_OPTIMIZATIONS -DENABLE_RELOADABLE_STRING -DENABLE_TCO -DENABLE_THREADING -DESCARGOT -DESCARGOT_32=1 -DGC_THREAD_ISOLATE -DNDEBUG`.
Not used: `ESCARGOT_SMALL_CONFIG` (drops regexp fast paths, uses /Os, LZ4 small mode — candidate for the 256 MB target, untested).

### 2.2 Source patches (in `patches\escargot\`, `all-patches.diff` = both)
1. `0001-windows-noicu-tzname.diff` — **required** for any Windows build with `ESCARGOT_LIBICU_SUPPORT=OFF`. Unpatched error [V] (`logs\escargot-build-x86-noicu-unpatched-fail.log`):
   `src\runtime\VMInstance.cpp(821): error C2589: '(': illegal token on right side of '::'` — the code writes `::_tzname[0]`, but UCRT defines `_tzname` as the macro `(*__tzname())`. Fix: drop the `::`.
2. `0002-msvc-run-js-catch-outside-cxx-handler.diff` — **behavioural fix for MSVC ABI**. `ByteCodeInterpreter.cpp` executes the JS `catch` body from *inside* the C++ `catch (const Value&)` handler (except under ASAN). With the Microsoft C++ ABI a handler runs on top of the not-yet-popped throwing frames, so after a stack-overflow `RangeError` the JS catch block still runs at overflow depth and **any function call inside the JS `catch` re-throws RangeError** [V: `try{f()}catch(e){print(e)}` at top level died with "Uncaught RangeError ... (3:26)" before the patch; fixed after]. The patch enables the existing ASAN code path (`shouldInterpretCatch`, run the catch body after leaving the handler) for `_MSC_VER`. Not needed on GCC/Clang (Itanium ABI unwinds first) [I].

### 2.3 Sizes (Release, MSVC /O2, CRT dynamically linked /MD)

| Artifact | x86 (i686) | x64 |
|---|---|---|
| `escargot.exe` shell, no ICU | 2,869,760 B (2.74 MB) | 4,546,048 B (4.34 MB) |
| `embed.exe` (my probe, whole engine linked statically) | 2,857,984 B | 4,532,224 B |
| `escargot.lib` (static, unlinked objects — not a footprint figure) | 34,303,880 B | 45,644,756 B |
| `third_party\GCutil\gc-lib.lib` | 785,768 B | 2,021,886 B |
| `libbf.lib` / `libsimdutf.lib` | 129,250 / 272,912 B | 259,252 / 957,344 B |
| `escargot.exe` with ICU binder + Intl (`x86-icu`) | 3,920,896 B (+1.05 MB; ICU itself is the OS DLL) | not built |
| `escargot.exe` THREADING=OFF (`x86-nothread`) | 2,377,216 B (2.27 MB, −0.49 MB; loses SharedArrayBuffer/Atomics) | not built |

Linking an embedder needs: `escargot.lib gc-lib.lib libbf.lib libsimdutf.lib` (+ `runtime-icu-binder-static.lib` and SDK `icu.lib` for the ICU variant) + `user32.lib` (bdwgc's abort handler references `MessageBoxA`) and `/DESCARGOT_EXPORT=` before including `EscargotPublic.h` (see `harness\smoke\escargot\build-embed.cmd`).

## 3. Smoke test (shell) [V]

`harness\smoke\escargot\smoke.js`, logs `logs\escargot-smoke-<variant>.log`.

- x86 no-ICU: **25 pass / 3 fail**; x64 no-ICU: 25/3; x86 ICU: **28/0**.
- Pass on all builds: eval (direct + indirect), `new Function`, `Function.prototype.toString` returns exact source text (comments/whitespace preserved; class methods, arrows), Promise/microtask ordering, async/await, async generators, `Promise.any/allSettled`, RegExp lookbehind, named groups, `s`/`u`/`d` flags, `matchAll`, typed arrays / ArrayBuffer / DataView (incl. BigInt64), Proxy/Reflect, property descriptors/freeze, BigInt, deep recursion (RangeError caught, process survives, repeatable), Date/UTC, Math.random, JSON (reviver/indent), labelled break/continue, getters/setters/private fields/static private, Symbol/iterators, generators, optional chaining/`??=`/numeric separators/`toSorted`/`at`/`Object.hasOwn`/`replaceAll`/WeakRef, Map/Set/WeakSet.
- Also present [V]: `Object.groupBy`, `Array.fromAsync`, `Promise.withResolvers`, `Promise.try`, `Iterator` helpers, Set methods, `RegExp.escape`, `Uint8Array.fromBase64`, `Math.sumPrecise`, `Error.isError`, `FinalizationRegistry`, `SharedArrayBuffer`/`Atomics` (threading build), regexp modifiers `(?i:...)`.
- The 3 failures are all ICU-dependent (see §5).
- Recursion depth with the default 1 MB Windows main-thread stack: **418 JS frames (x86), 429 (x64)** before RangeError — see §4.5.
- Engine bug found [V, both ICU and no-ICU]: v-flag class intersection with a negated nested class is wrong: `/[[a-z]&&[^b]]/v.test('c')` → `false` (expected true); `/[[^b]&&[a-z]]/v.test('c')` → `false`. Plain `&&`/`--` with positive classes work.
- Shell-only noise: the shell prints "Unhandled promise reject ..." at rejection time even when a handler is attached later in the same tick.
- Not in the engine (host must provide): `console`, `setTimeout`, `queueMicrotask`, `structuredClone`, `TextDecoder`, `atob`. The shell provides `print`, `read`, `load`, `drainJobQueue` etc.

## 4. Embedding API probe [V]

Program: `harness\smoke\escargot\embed.cpp` (only `src/api/EscargotPublic.h` + 9 hand-declared bdwgc functions). Built with `harness\smoke\escargot\build-embed.cmd <arch> [suffix]` → `build\escargot\<arch>\embed.exe`. Logs: `logs\escargot-embed-x86.log`, `-x64.log`, `-x86-munmap.log`.

### 4.1 Boot / evaluate a file from disk [V]
`Globals::initialize(PlatformRef*)` (once per process; host subclasses `PlatformRef`, pure virtuals: `markJSJobEnqueued`, `markJSJobFromAnotherThreadExists`, `onLoadModule`, `didLoadModule`) → `VMInstanceRef::create(locale, timezone, baseCacheDir)` → `ContextRef::create(vm)` → `ctx->scriptParser()->initializeScript(ScriptSourceRef::createFromUTF8(buf,len), srcName, isModule)` → `Evaluator::execute(ctx, [](ExecutionStateRef*, ScriptRef* s){ return s->execute(state); }, script)`. Result is `Evaluator::EvaluatorResult` (`isSuccessful()`, `result`, `error`, `stackTrace`, `resultOrErrorToString(ctx)`). Parse errors come back as `parseErrorMessage/parseErrorCode`, uncaught exceptions with a stack trace (file:line:col) — both exercised.
For big sources there are also `ScriptSourceRef::createFromAlreadyAllocatedUTF8Buffer` and `createReloadableUTF8` (source can be dropped from RAM and re-read via callback) [S].

### 4.2 Native callback [V]
`FunctionObjectRef::create(state, FunctionObjectRef::NativeFunctionInfo(AtomicStringRef* name, NativeFunctionPointer fn, argc, isStrict, isConstructor))`, signature `ValueRef* fn(ExecutionStateRef*, ValueRef* thisValue, size_t argc, ValueRef** argv, bool isConstructorCall)`; installed with `ctx->globalObject()->set(state, name, fn)`. Throwing into JS: `state->throwException(TypeErrorObjectRef::create(state, msg))` (caught by JS `try/catch`, or surfaces as `EvaluatorResult.error`). `FunctionTemplateRef`/`ObjectTemplateRef` need `-DESCARGOT_USE_EXTENDED_API=ON` [S].

### 4.3 Draining microtasks [V]
`while (vm->hasPendingJob()) { auto r = vm->executePendingJob(); }` — jobs are never run implicitly; `PlatformRef::markJSJobEnqueued(ctx)` notifies the host (2 calls observed for 3 jobs → use it as a "dirty" flag). Order verified `sync,micro1,async,micro2`. Host-scheduled work: `vm->enqueueEvaluateJob(ctx, cb, data)`. Cross-thread wakeups: `hasPendingJobFromAnotherThread()/executePendingJobFromAnotherThread()` [S].

### 4.4 Heap limit / OOM [V]
- GC is `third_party/GCutil` = bdwgc 8.3 fork (conservative, non-moving, mark-sweep; `GC_THREAD_ISOLATE` per-thread heaps when threading is on). The public API exposes **no heap limit**; `Memory::` has only `gc()`, `heapSize()`, `totalSize()`, `setGCFrequency(n)` (= `GC_set_free_space_divisor`, default 12 set in `Heap::initialize`), `disableGC/enableGC`, GC event listeners.
- Knobs that work, because bdwgc is statically linked: `GC_set_max_heap_size(bytes)` (called after `Globals::initialize`) or env `GC_MAXIMUM_HEAP_SIZE=<bytes>` (also `GC_INITIAL_HEAP_SIZE`, `GC_FREE_SPACE_DIVISOR`, ...). Both verified to cap the heap.
- **Default OOM behaviour = `abort()`.** `Heap::initialize` installs `GC_set_oom_fn` that logs and aborts. Observed with a 48 MB cap: `Out of memory allocating 4096 bytes (GC heap: 50331648 bytes, free: 0 bytes, unmapped: 0 bytes).` then process exit (abort). JS never sees an exception; there is no catchable JS-level OOM for GC allocations.
- Experiment — host replaces `GC_set_oom_fn` with a function that throws a foreign C++ exception (`HostOOM`), caught around `Evaluator::execute`, then drops the VM and creates a new one: **worked on x86 (heap fully reusable, new VM fine) but on x64 the old heap was NOT reclaimed after unwinding (GC_free 0.03 MB of 48 MB) and the next allocation hit OOM again → abort.** Conclusion: unsupported/unsafe; treat GC OOM as process-fatal. Practical soft limit: poll `Memory::heapSize()` from native callbacks / a `Memory::addGCEventListener(RECLAIM_END, ...)` flag and stop cooperatively, plus a hard `GC_set_max_heap_size` backstop, ideally with the engine in its own process.
- ArrayBuffer backing stores are **outside** the GC heap: allocated through `PlatformRef::onMallocArrayBufferObjectDataBuffer/onFree.../onRealloc...` (host can account them; engine hard limit `ArrayBuffer::maxArrayBufferSize` = 210,000,000 bytes → RangeError "ArrayBuffer buffer allocation failed" [V]). **Returning `nullptr` from the platform allocator is not checked → access violation** [V, `abuf-cap` mode, rc=139]; a host quota must be enforced differently (e.g. pre-check in JS-visible wrappers or throw a host exception).
- JS-level size errors that are catchable [V]: string longer than `STRING_MAXIMUM_LENGTH` (512 MB chars) → `RangeError: Invalid string length`.

### 4.5 Stack limit [V]
- No runtime API. The limit is computed per thread in `ThreadLocal::initialize`: on Windows `GetCurrentThreadStackLimits()` low address + `STACK_FREESPACE_FROM_LIMIT` (256 KB); on POSIX `pthread_getattr_np` stack, capped at `STACK_USAGE_LIMIT` (4 MB; 2 MB with `ESCARGOT_TEST`). Both are compile-time `#ifndef` macros in `src/Escargot.h` (override with `-DESCARGOT_CXXFLAGS_FROM_EXTERNAL`/CXXFLAGS) [S]. `StackOverflowDisabler` (RAII) temporarily removes the check. `ExecutionStateRef::checkStackOverflow()` lets native code participate.
- So the host controls depth via the **thread stack size** [V, `embed.exe stack <MB>`, VM created on a `_beginthreadex` thread after `Globals::initializeThread()`]:

  | thread stack | x86 depth (plain JS recursion) | x86 depth (JS↔Array.prototype.map) | x64 plain |
  |---|---|---|---|
  | 1 MB (default exe) | 421 | 341 | 432 |
  | 8 MB | 4376 | 3543 | 4492 |
  | 32 MB | 17935 | 14523 | — |

  ≈ 1.75 KB of native stack per JS call on MSVC x86 (the interpreter is recursive: one C++ `Interpreter::interpret` frame chain per JS call). Overflow always produced a clean `RangeError: Maximum call stack size exceeded`, never a crash, including in the parser (`RangeError: too many recursion in script` for 100k nested parens), `JSON.parse('['*200000)` (RangeError; SyntaxError when the stack is big enough) and a 50k-step regex alternation.
- **Recommendation: run the VM on a dedicated thread with a ≥8 MB stack** (or link the exe with `/STACK`). 418 frames on the default 1 MB stack is too little for real-world minified code.

### 4.6 Interrupting `while(true){}` from the host [V]
- **There is no interrupt/terminate API** (nothing like V8 `TerminateExecution`, JSC watchdog or QuickJS `JS_SetInterruptHandler`). Grep of `src/api` and the interpreter: no loop back-edge check, no termination flag. `embed.exe interrupt-loop`: a watchdog thread could do nothing but `TerminateProcess` after 3 s (rc=42).
- What does work: **cooperative interruption at native-call boundaries.** JS exceptions are C++ exceptions of type `Escargot::Value`, and every engine `catch` is `catch (const Value&)`; a host exception of another type thrown from a native callback therefore propagates through all JS frames, is not catchable by JS `try/catch`, skips JS `finally`, and arrives at the host's `try` around `Evaluator::execute`. `embed.exe interrupt-callback`: `while(true){ try{ hostTick() }catch(e){} finally{fin++} }` was stopped after 1000–1015 ms by a watchdog-set atomic flag; the **same VM/context kept working afterwards** (eval, promise jobs, recursion guard) on x86 and x64. This is not a documented contract (engine RAII state is unwound by C++ destructors, but nothing guarantees internal invariants) — safest is to discard the VM afterwards.
- Unverified alternative [S/I]: build with `-DESCARGOT_DEBUGGER=ON` and install a `DebuggerOperationsRef::DebuggerClient` (`ContextRef::initDebuggerClient`, `setAsAlwaysStopState`): the bytecode then contains `BreakpointDisabled/Enabled` ops at statement starts (so loops with a non-empty body hit the debugger hook each iteration; `while(true){}` with an empty body has no per-iteration breakpoint), lazy compilation is disabled and code cache is incompatible. Costly; not tried.
- Net: a tight pure-JS loop without calls/allocations cannot be stopped in-process. For hostile/untrusted code (BotGuard) plan for a watchdog that kills the engine **process** or thread host.

### 4.7 Code cache / bytecode cache
- Exists: `-DESCARGOT_CODE_CACHE=ON`; third arg of `VMInstanceRef::create(locale, timezone, baseCacheDir)` (cache lives in `<baseCacheDir>/Escargot-cache/`, index file `cache_list`, one file per script keyed by source hash+length); tuning via `VMInstanceRef::isCodeCacheEnabled()`, `setCodeCacheMinSourceLength` (default 8 KB), `setCodeCacheMaxCacheCount` (default 16), `setCodeCacheShouldLoadFunctionOnScriptLoading`. It is transparent (no explicit serialize/deserialize API) [S].
- **Does not work on Windows** [V]: `CodeCache.h` has `#ifndef OS_POSIX #error "Code Cache does not support OS other than POSIX"`; implementation uses `dirent.h`, `flock`, `unistd.h`. In my Windows builds `isCodeCacheEnabled()` returns 0. Also mutually exclusive with `ESCARGOT_DEBUGGER` (`#error`). A Windows port would be a small patch (mkdir/dir-lock/dir-scan); not done. Must be validated on the Linux target in the next phase.

### 4.8 Heap usage statistics [V]
- `Memory::heapSize()` (= `GC_get_heap_size`, mapped heap excluding unmapped), `Memory::totalSize()` (= `GC_get_total_bytes`, cumulative bytes allocated). Extra via bdwgc directly: `GC_get_free_bytes`, `GC_get_unmapped_bytes`, `GC_get_memory_use`, `GC_get_gc_no`. Live bytes ≈ heapSize − free.
- GC notifications: `Memory::addGCEventListener(MARK_START|MARK_END|RECLAIM_START|RECLAIM_END, cb, data)` [S]. `-DESCARGOT_MEM_STATS=ON` adds a per-type dump (not built).
- Footprint levers: `vm->enterIdleMode()` (GC + prune bytecode + compress strings + drop regexp cache), `vm->setConfig(ConfigFlag::PruneCompiledByteCodesWhileGC | CompressCompressibleStringsWhileGC | ...)`, `setMaxCompiledByteCodeSize` (default 256 KB of live bytecode before pruning) [S].
- Example [V, x86]: 200k small objects → heapSize 13.08 MB, private 16.5 MB.

### 4.9 Create/destroy VM ×100 [V]
Each cycle: `VMInstanceRef::create` + `ContextRef::create` + 5 native fns + script allocating 50k objects + 1 MB Uint8Array + a promise job, then `ctx.release(); vm.release(); Memory::gc()`.

| build | start (engine init, no VM) | after 1 | after 10 | after 25 | after 100 | after 5 more `gc()` |
|---|---|---|---|---|---|---|
| x86 upstream GC config: working set / private | 6.33 / 2.51 MB | 10.84 / 6.06 | 11.70 / 6.82 | 14.39 / 9.48 | **14.39 / 9.48** | 14.39 / 9.48 |
| x64 upstream GC config | ~7.5 / ~3 | 15.03 / 10.14 | — | — | **16.56 / 11.17** | 16.56 / 11.17 |
| x86 `munmap` variant | 6.36 / 2.52 | 7.73 / 2.84 | 7.78 / 2.89 | 7.90 / 2.89 | **7.91 / 2.90** | 7.64 / 2.63 |
| x86, "light" cycles (VM+context+`1+1`) | 6.32 / 2.51 | 7.36 / 2.78 | 7.46 / 2.78 | — | **7.52 / 2.78** | — |

- **No leak**: memory plateaus (identical numbers from cycle 25 to 100); ArrayBuffer bytes outstanding in the host allocator after the run: 0; `GC_free` ≈ whole heap after each destroy (6.6 of 6.83 MB), i.e. the VM is fully collected even with a conservative collector.
- **Memory is not returned to the OS in the upstream Windows config**: `third_party/GCutil/CMakeLists.txt` builds bdwgc for MSVC with `USE_WINALLOC` and without `USE_MUNMAP`, so `GC_unmapped` stays 0 and private bytes never drop (also after the 48 MB OOM test: private stayed 51.8 MB). The engine calls `GC_set_force_unmap_on_gcollect(1)`, which is a no-op there.
- With `-DGCUTIL_CFLAGS_FROM_EXTERNAL=-DUSE_MUNMAP=1;-DMUNMAP_THRESHOLD=1` (`munmap` variant) memory **is** returned on Windows: 16.5 MB → 3.8 MB private after dropping 200k objects + `Memory::gc()`; 51.8 → 3.85 MB after the OOM test. The non-Windows hosted config already has `-DUSE_MMAP=1 -DUSE_MUNMAP=1 -DMUNMAP_THRESHOLD=1` [S], so Linux/ARM should behave like the `munmap` row [I — to verify on target].
- `Globals::finalize()` does not release the remaining heap in either config (private bytes unchanged).

### 4.11 Memory retained after VM destroy following a large parse [V]
`embed.exe bigparse fixtures\2026-12-06\player-05692067-main.js` (parse + run to first DOM access, then drop VM + `Memory::gc()`, then `Globals::finalize()`), private bytes:

| build | after eval | VM alive, after gc | VM destroyed + gc | after `Globals::finalize` |
|---|---|---|---|---|
| x86 (upstream GC config) | 15.20 MB | 15.21 MB | **13.62 MB** (GC_free 9.66 of 10.84 MB heap, unmapped 0) | 13.63 MB |
| x86-munmap | 14.82 MB | 12.63 MB | **4.98 MB** (unmapped 8.66 MB) | **2.82 MB** |

The harness observation "~190 MB private retained after VM destroy" is the same effect at full-workload scale: in the upstream Windows config the bdwgc heap is free internally (reusable by the next VM) but never decommitted. **The `munmap` variant fixes it in every case I measured** (this table, §4.9, and 51.8 → 3.85 MB after the 48 MB OOM test). I did not reproduce the 190 MB case itself (no DOM shim here) — relink the harness against `build\escargot-munmap` to confirm. `gc-lib.lib` is the only library that differs, so swapping just that file into the existing link should be enough [I]. Linux builds have `USE_MUNMAP` by default [S].

### 4.10 Idle runtime [V]
Process with CRT only → after `Globals::initialize` → + 1 VM + 1 context + 5 native functions + one eval:

| | process start | engine init | idle VM (private / working set) | GC heapSize |
|---|---|---|---|---|
| x86 | 1.48 MB private | 2.51 | **2.78 MB / 7.36 MB** | 0.50 MB (0.22 free) |
| x64 | 2.27 | — | **4.08 MB / 9.16 MB** | 0.50 MB |

So an idle Escargot VM costs ≈1.3 MB private (x86) on top of the bare process. With real code: evaluating the 3.1 MB `player-05692067-main.js` fixture up to its first `ReferenceError: document is not defined` (line 9441) took the x86 process to ~15 MB private, GC heap 10.8 MB ; 2.3 s wall on an otherwise busy machine.

## 5. ICU findings

### Without ICU (`ESCARGOT_LIBICU_SUPPORT=OFF`) [V unless noted]
- `Intl`, `Temporal` undefined. `toLocaleString` falls back to non-localized output.
- **`\p{...}`/`\P{...}` Unicode property escapes are a SyntaxError ("invalid property expression")**. In a regex *literal* this is an early error that rejects the whole script. (The current fixtures contain no `\p{` — checked with `grep -F` over all 11 files.)
- Case-insensitive matching is ASCII-only: `/é/i.test('É')` false, `/[а-я]/i.test('Ж')` false, `/\u017f/iu.test('s')` false.
- Non-ASCII named groups `(?<год>...)` → SyntaxError "invalid group specifier name".
- `String.prototype.normalize` is missing entirely (TypeError "Callee is not a function object").
- Case conversion is incomplete outside ASCII/Latin-1: `'άσος'.toUpperCase()` unchanged, `'İ'.toLowerCase().length` 1 (should be 2); `'ß'.toUpperCase()` → `SS` works. `localeCompare` is code-unit order.
- **Local time zone is always UTC**: `getTimezoneOffset()` = 0 and `Date#toString` prints `GMT+0000` although the name of the Windows zone is shown ("GTB Standard Time"). `DateObject::applyLocalTimezoneOffset` sets std/dst offset to 0 without ICU [S] — platform-independent.
- Fixture relevance: the player uses `Intl.DateTimeFormat`/`Intl.NumberFormat` (3 references each in `player-05692067-main.js`) and `localeCompare` (2) — presumably feature-detected/guarded [I, not executed].

### With ICU on Windows
- `icu-dlopen` variant (`-DESCARGOT_LIBICU_SUPPORT=ON -DESCARGOT_LIBICU_SUPPORT_VENDORED=OFF -DESCARGOT_LIBICU_SUPPORT_WITH_DLOPEN=ON`): builds with no ICU headers or libs installed (the binder ships its own type declarations; `icu.lib` comes from the Windows SDK) and at runtime does `LoadLibraryA("icu.dll")` [S]. On this machine `C:\Windows\System32\icu.dll` (2.26 MB) and `SysWOW64\icu.dll` (1.86 MB) exist (Windows 10 ≥ 1903 ships them). **Works [V]**: smoke 28/28, `\p{}` (General_Category, Script, Emoji), non-ASCII `/i`, `normalize`, Greek upper-casing, `Intl` object, correct local time zone (−120/−180 min). Exe grows by ~1.05 MB.
- Limits of the OS ICU [V]: `Temporal needs 74+ version of ICU` is printed and `Temporal` stays undefined (Windows 10 21H2's ICU is older); `\p{RGI_Emoji}` (property of strings) matches nothing.
- Upstream default (`VENDORED=ON` on Windows) wants vcpkg-built ICU DLLs (`icuuc`, `icuin`, `icudt` ≈ 30+ MB) next to the exe — not built here.
- For the real target (Linux ARM32): options are system libicu via dlopen binder (default on Linux), pkg-config link, or `-DESCARGOT_LIBICU_SUPPORT_VENDORED=ON` which builds the `third_party/icu` (78.1) submodule statically with data filtered to what Escargot uses (`build/icu-filters`) [S]. Size/RAM cost of the vendored build is unknown until built in the Linux phase.

## 6. Limitations relevant to large minified browser scripts (YouTube player ~3 MB, BotGuard VM)

- **Pure interpreter, no JIT** (register bytecode, computed goto on GCC/Clang, switch dispatch on MSVC). Regex: YARR *interpreter* only [S].
- **Parse/startup [V]**: all player variants parse; functions are compiled lazily to bytecode on first call (source text must stay available — it also backs `Function.prototype.toString`, which returns exact source [V], important for BotGuard-style integrity checks). `player-05692067-main.js` (3.1 MB): parse + execute up to the first `document` access = 2.33 s on x86 (machine shared with other builds, so an upper bound), GC heap 10.8 MB, private 15.2 MB. The main harness (other agent) reports the full player and BotGuard workloads pass against these libs.
- `botguard-interpreter.js` (64 KB) parses and runs to `ReferenceError: window is not defined` (needs the host DOM shim) [V].
- **Call depth**: only ~420 frames on a 1 MB stack; must give the VM thread a large stack (§4.5). On Linux the engine caps usable stack at 4 MB (`STACK_USAGE_LIMIT`) [S] → expect roughly 2–2.5k frames with GCC frame sizes [I]; raise the macro if needed.
- **No preemption** (§4.6): a runaway loop needs process-level kill.
- **OOM aborts the process** (§4.4).
- **MSVC-only catch-depth bug** (patch 0002) — irrelevant for GCC/Clang targets.
- Per-function limits [S]: bytecode register index is `uint16_t` (`REGISTER_LIMIT` 65535; ≤32767 temporaries, ≤16383 locals per function); `LexicalBlockIndex` is `uint16_t`. Generated code with huge single functions could hit these (not hit by the fixtures up to the first DOM access).
- **No-ICU gaps** (§5): `\p{}`, Unicode `/i`, `normalize`, `Intl`, local time zone. If player code paths hit any of these, an ICU build is required.
- Conservative GC: stale stack words can keep garbage alive (seen in the x64 OOM experiment); heap is non-moving → fragmentation; ArrayBuffers are malloc'd outside the GC heap (engine triggers GC based on ArrayBuffer pressure: `collectGarbageForArrayBufferAllocation`) [S].
- `eval`/`new Function` fully supported; a host hook exists to veto them (`ContextRef::setSecurityPolicyCheckCallback`) [S]. `ContextRef::setVirtualIdentifierCallback` can lazily resolve unknown globals — handy for a DOM shim [S].
- Memory helpers for big sources: `CompressibleString` (LZ4-compress idle source strings), `ReloadableString`/`ScriptSourceRef::createReloadableUTF8` (drop source and reload from disk), bytecode pruning, `enterIdleMode()` [S].

## 7. Node-API layer

- Exists: `-DESCARGOT_NAPI=ON` (`src/napi`, docs `docs/n-api.md`): Node-API v10 plus C hosting API (`napi_create_platform`, `napi_create_environment`, `escargot_napi_pump_message_loop`), and a C API (`ESCARGOT_C_API`, `src/capi/EscargotC.cpp`) [S].
- Costs/constraints [S]: requires **libuv via pkg-config** and links `dl` + `-rdynamic` (POSIX-oriented; no Windows CI for it); forces `ESCARGOT_USE_EXTENDED_API`; the C++ public API is hidden (shell cannot be built together); needs the `test/napi-tc` headers (Node repo sparse checkout).
- **Recommendation: not worth it here.** Everything in §4 (jobs, GC knobs, platform hooks, script sources, stack trace data, virtual identifiers) is only reachable through `EscargotPublic.h`; Node-API would add libuv and an abstraction layer for no functional gain. Use it only if engine-agnostic addon reuse becomes a goal.

## 8. Porting notes

### ARM32 Linux (final target)
- First-class upstream target [S]: CI job `build-test-on-self-hosted-arm32-docker` (arm32v7/ubuntu:24.04, gcc+clang, `-DCMAKE_SYSTEM_PROCESSOR=arm32 -DESCARGOT_THREADING=ON -DESCARGOT_TEMPORAL=OFF -DESCARGOT_TLS_ACCESS_BY_ADDRESS=ON`) and Tizen armv7l; README publishes ARM32 benchmarks. There is a GCC-only Thumb-2 interpreter dispatch optimisation (`ESCARGOT_ARM32_THUMB_DISPATCH`, needs python+objdump/objcopy).
- C++ standard: **`-std=c++11`** for GCC and Clang (only MSVC uses C++17). `-fno-rtti`, exceptions **required** (JS throw = C++ throw). Minimum compilers: Clang ≥ 6 (`#error` in `Escargot.h`); GCC has no explicit gate (C++11; CI uses current GCC) [S].
- Value model on 32-bit: 8-byte NaN-boxed `Value` (tag/payload) with 4-byte encoded slots in objects; doubles outside int32 are heap-boxed (`ESCARGOT_32`) [S].
- Build needs python3 at build time (Unicode table generation) and pkg-config when ICU is linked.
- Threading ON: needs `__thread`, pthreads, `libatomic` on some toolchains (Tizen branch links `atomic` explicitly; ARMv7 has native 64-bit atomics via LDREXD, ARMv6 and older do not) [S/I]. Threading OFF removes TLS use except two `thread_local bool`s in `EscargotPublic.cpp`.
- GC: bdwgc Linux/ARM is a mainstream config; hosted non-Windows build uses mmap/munmap (memory returned to OS), `/proc`-free stack discovery via pthread attrs for the engine's stack limit, and (threading builds) optional incremental GC with mprotect/userfaultfd dirty bits (`Globals::InitializeOption::PreferIncrementalGC`) [S].
- Code cache is available there (POSIX) — the place to test it.
- Expect smaller binaries than MSVC (`-fdata-sections -ffunction-sections --gc-sections`; `MinSizeRel` maps to `-Os`; `ESCARGOT_SMALL_CONFIG`) [I].

### Old Apple OS (iOS 4–7 era toolchains)
- Upstream iOS support is **arm64 only**, modern Xcode, vendored ICU or none [S]. armv7/armv7s iOS is not a configured target (`build/target.cmake` ios branch), so this is a port.
- Language level: C++11 core **and library** (`std::atomic`, `<mutex>`, `<random>`, `<tuple>`, `std::function`, unordered containers) → needs **libc++**, i.e. deployment target ≥ iOS 5; iOS 4 (libstdc++ 4.2 only) would need a bundled C++ runtime [I].
- `Escargot.h` rejects `__clang_major__ < 6` → Xcode 4.x/5.x Apple clang is refused outright; realistic route is a modern clang cross-targeting `armv7-apple-ios5+` with an old SDK [I].
- TLS: `thread_local`/`__thread` are not available on iOS before 9 (and never for armv7 with old Xcode). Build with `ESCARGOT_THREADING=OFF` (then `MAY_THREAD_LOCAL` is empty) and patch the two unconditional `thread_local bool` in `src/api/EscargotPublic.cpp` (there is already an `OS_BAREMETAL` branch with plain statics to copy) [S]. The TLS-offset optimisations are documented as broken on Darwin and default OFF.
- Atomics: with threading OFF only `std::atomic<size_t>` refcounts remain (32-bit, lock-free on ARMv6K+/ARMv7) [S/I].
- GC assumptions: bdwgc supports Darwin/ARM (`darwin_stop_world.c`, Mach thread APIs) but GCutil is a fork (8.3-pre) whose Darwin path is only exercised on arm64/x86-64; stack bounds come from `pthread_get_stackaddr_np` (available on old iOS). Non-moving conservative GC needs no JIT/W^X permission, which suits iOS. mmap-based heap + munmap are fine on iOS. Incremental (Mach exception based) GC is explicitly unsupported on Darwin [S].
- Computed-goto interpreter uses ELF-specific bootstrap; non-ELF (Mach-O) falls back to `ESCARGOT_COMPUTED_GOTO_INTERPRETER_INIT_WITH_NULL` automatically [S].
- No ICU on old iOS unless vendored → expect the no-ICU limitations of §5.

## 9. Files

- Build script: `C:\proj\BoxTube\scripts\build-escargot-win.cmd`
- i686: `C:\proj\BoxTube\build\escargot\x86\escargot.exe`, `escargot.lib`, `third_party\GCutil\gc-lib.lib`, `libbf.lib`, `libsimdutf.lib`, `embed.exe`
- x64: same under `C:\proj\BoxTube\build\escargot\x64\`
- Variants: `build\escargot\x86-icu`, `x86-munmap`, `x86-nothread`
- Patches: `C:\proj\BoxTube\patches\escargot\0001-windows-noicu-tzname.diff`, `0002-msvc-run-js-catch-outside-cxx-handler.diff`, `all-patches.diff` (apply with `git apply` in `engines\escargot`; the working tree currently has them applied)
- Harness: `C:\proj\BoxTube\harness\smoke\escargot\` — `smoke.js`, `regex-unicode.js`, `embed.cpp`, `embed-basic.js`, `build-embed.cmd`
- Logs: `C:\proj\BoxTube\logs\escargot-*.log`

## 10. Not done / open

- Code cache could not be exercised (POSIX-only) — verify on Linux.
- Debugger-based interruption not built/tested.
- Vendored/vcpkg ICU build not attempted; ICU only tested through the OS `icu.dll`.
- clang-cl build not attempted. No WASM build (off by choice; pulls in walrus as a DLL).
- The player script was only run up to its first DOM access; no DOM shim here.
- `ESCARGOT_SMALL_CONFIG` not measured.
