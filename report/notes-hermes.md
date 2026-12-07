# Hermes V1 (Static Hermes) — engine notes

Everything under "Verified" was run on this machine (Windows 10, MSVC 19.51 / clang-cl from VS 18 BuildTools).
Items marked **[inferred]** come from reading source/docs and were not executed.

## 1. Branch / commit

| What | Value |
|---|---|
| Repo | https://github.com/facebook/hermes |
| Branch used | `static_h` — this is the repository's default branch (`HEAD` == `static_h`) |
| Commit used | `06df7c8c1573fea707cc401a452896c5a299ef7b` (2026-12-04, "JIT: forward the caller's arguments for CallBuiltin applyArguments…") |
| Reported version | `Hermes release version: 1.0.0`, HBC bytecode version 100, `HermesInternal.getRuntimeProperties()["Static Hermes"] === true` |
| Legacy line (not built) | `main` @ `4edeeb7bf5e7c90b96e44e007f3b56c96b61f2b6` |
| Latest V1 release tag (not built) | `hermes-v260318099.0.9` @ `68272abc6b3079246c1972be443f595be07dde08` (branch `260318099.0.0-stable`, bytecode v99) |

Why: `doc/Branches.md` in the repo states that all development happens on `static_h`, that releases cut from it are what
React Native calls "Hermes V1", and that `main` is the legacy 0.x engine that gets no new features. Static Hermes was
**not** merged into `main`. The tip of `static_h` was chosen because it is the default branch; for a product build, pin
the newest `hermes-v2603…` tag instead (bytecode version differs: 99 vs 100, so `.hbc` caches are not interchangeable).
Classic Hermes (`main`) was not built (not cheap: a second full build).

Clone was `--depth 1`. Local modifications are in `patches\hermes\0001-windows-clangcl-and-napi-test-importlib.diff`.

## 2. Builds

Script: `scripts\build-hermes-win.cmd <x86|x64> [msvc|clangcl] [targets…]` (loads vcvars itself; `HERMES_JOBS`, `HERMES_EXTRA_CMAKE` env overrides).

| Build | Dir | Result |
|---|---|---|
| i686, MSVC cl 19.51 | `build\hermes\x86` | **works** (needs patch hunk 1) |
| i686, clang-cl `-m32` + MS `link.exe` | `build\hermes\x86-clangcl` | **works** (needs patch hunks 2–4 and `-DCMAKE_LINKER=link.exe`) |
| x86-64, MSVC cl 19.51 | `build\hermes\x64` | **works** |

Targets built in each: `hermesvm` (DLL, VM + runtime compiler), `hermesvm_a` (static), `hermesvmlean` / `hermesvmlean_a`
(bytecode-only VM), `jsi`, `hermes.exe` (shell/REPL), `hermesc.exe`, `shermes.exe`, plus `compileJS` and `shermes_console`.

CMake options used (all builds):
`-G Ninja -DCMAKE_BUILD_TYPE=Release -DHERMESVM_HEAP_HV_MODE=HEAP_HV_PREFER32 -DHERMESVM_EXCEPTION_ON_OOM=ON
-DHERMES_ENABLE_INTL=OFF -DHERMES_ENABLE_DEBUGGER=OFF -DHERMES_ENABLE_TEST_SUITE=OFF -DHERMES_BUILD_LEAN_LIBHERMES=OFF`.
Defaults left alone: `HERMESVM_GCKIND=HADES`, `HERMESVM_ALLOW_JIT=0`, `HERMES_ENABLE_NAPI=ON`, `HERMES_ALLOW_BOOST_CONTEXT=1`,
`HERMES_CHECK_NATIVE_STACK=ON`, `HERMESVM_LOG_HEAP_SEGMENT_SIZE=22` (4 MB segments), `/MD` CRT, C++20 under MSVC (C++17 otherwise).

Value encoding / heap options:
* `HERMESVM_HEAP_HV_MODE` = `HEAP_HV_64` (default, 64-bit NaN-boxed heap values everywhere) | `HEAP_HV_PREFER32` | `HEAP_HV_BOXED`.
* Used `HEAP_HV_PREFER32`. On 32-bit this defines `HERMESVM_BOXED_DOUBLES` (32-bit heap values, doubles that are not
  small ints are boxed on the heap). On 64-bit with Hades it defines `HERMESVM_COMPRESSED_POINTERS` + `HERMESVM_BOXED_DOUBLES`
  + `HERMESVM_CONTIGUOUS_HEAP` (heap is one reserved ≤4 GB region). Verified in `build.ninja` DEFINES for x86: `-DHERMESVM_BOXED_DOUBLES`.
* GC: Hades. Reported as `hades (incremental)` on x86 and `hades (concurrent)` on x64 (concurrent GC thread only on 64-bit).
* Interpreter dispatch: MSVC has no computed goto → switch interpreter (`HERMESVM_INDIRECT_THREADING=OFF`); clang-cl → threaded (`ON`).
* The JIT (`HERMESVM_ALLOW_JIT`) is off and is not relevant for ARM32 **[inferred: JIT backends are arm64/x86-64 only]**.

Intl: OFF. `Intl` is `undefined`; `toLocaleString` falls back to a fixed en-US-like format
(`new Date(0).toLocaleString()` → `"Jan 1, 1970, 2:00:00 AM"`, numbers are not grouped). Per `doc/Features.md` /
`doc/IntlAPIs.md` the only Intl backends are Android (Java via fbjni) and Apple (Foundation); there is no ICU/Windows/Linux
backend, and upstream recommends a polyfill (FormatJS) **[inferred — I did not try `-DHERMES_ENABLE_INTL=ON` on Windows]**.

Build problems hit and fixes (all in the patch):
1. MSVC/Ninja, configure-time: `ninja: error: build.ninja:2121: multiple rules generate external/node-api-tests/hermes/test_exception.lib`
   — two Node-API test addons share an import-lib name. Fix: set `ARCHIVE_OUTPUT_DIRECTORY` per addon
   (alternative without patch: `-DHERMES_ENABLE_NAPI=OFF`).
2. clang-cl: `jsi.cpp(113,5): error: cannot use 'throw' with exceptions disabled` (and
   `clang-cl: warning: unknown argument ignored in clang-cl: '-fexceptions' / '-fno-rtti'`). The CMake code treats clang-cl as
   GCC-compatible and passes GNU EH/RTTI flags. Fix: use `/EHsc`, `/GR`, `/GR-` when `CLANG_CL`/`MSVC` (Hermes.cmake, jsi, lib/VM).
3. clang-cl + lld-link: `lld-link: error: could not open 'hermesvm_a': no such file or directory` (`/WHOLEARCHIVE:hermesvm_a`
   without `.lib`). Fix: `-DCMAKE_LINKER=link.exe` (needs a fresh `CMakeCache.txt`). Static libs were fine either way.
Logs: `logs\hermes-x86-msvc-*.log`, `logs\hermes-x64-msvc-build.log`, `logs\hermes-x86-clangcl-build{,2,3,4,5}.log`.

Cosmetic: `hermes --version` prints "DEBUG build" in the LLVH banner under MSVC even though flags are `/O2 /DNDEBUG`
(verified in `build.ninja`; `getRuntimeProperties().Build == "Release"`).

## 3. Sizes (Release, no PDB, dynamic CRT)

| Artifact | i686 MSVC | i686 clang-cl | x64 MSVC |
|---|---|---|---|
| `hermesvm.dll` (VM + runtime compiler + JSI impl + Node-API) | 3,625,984 | 4,606,976 | 4,128,768 |
| `hermesvmlean.dll` (no parser/compiler) | 2,223,104 | 2,678,784 | 2,450,432 |
| `hermes.exe` (shell, static VM) | 4,341,248 | 5,272,064 | 4,997,632 |
| `hermesc.exe` | 2,472,960 | 2,962,432 | 2,931,712 |
| `shermes.exe` | 2,110,976 | 2,482,688 | 2,500,608 |
| `jsitest.exe` (our host, static `hermesvm_a` + compileJS) | 3,699,712 | 4,578,816 | 4,203,008 |

So the runtime compiler costs about 1.4 MB over the lean VM on i686.

## 4. Memory (jsitest, Windows counters)

| | i686 MSVC | i686 clang-cl | x64 MSVC |
|---|---|---|---|
| Process before any runtime: private / working set | 0.93 / 4.34 MB | 0.92 / 4.27 | 0.76 / 3.46 |
| One idle default runtime: private / working set | 18.25 / 6.52 MB | 18.24 / 6.50 | 22.21 / 5.82 |
| → idle runtime cost: private / working set | **≈17.3 / 2.2 MB** | ≈17.3 / 2.2 | ≈21.5 / 2.4 |
| After destroying it: private | 1.16 MB | 1.20 | 1.11 |
| 100× create+eval+drain+destroy: Δprivate / Δworking set | +0.50 / +0.59 MB | +0.60 / +0.53 | +0.34 / +0.43 |
| bare create+destroy | 1.5 ms | 1.4 ms | 3.1 ms |

Private bytes of an idle runtime are mostly committed-but-untouched memory (fresh `hermes_heapSize` = 8 MB = two 4 MB
segments, plus the register stack); touched memory is ~2 MB. `InitHeapSize` 1 MB did not lower it (segment granularity).
No leak trend over 100 cycles (the +0.3–0.6 MB appears once and does not grow in the second, bare loop).

Loading the real 2.98 MB player (`fixtures\2026-12-06\player-05692067-main.js`; it throws `Property 'document' doesn't exist`
almost immediately, so this is load/compile cost only), i686:

| Path | MSVC | clang-cl | extra private bytes while runtime alive |
|---|---|---|---|
| Source, default `SmartCompilation` (lazy) | 930–950 ms | 1000–1180 ms | **≈81–84 MB** |
| Source, `ForceEagerCompilation` | 2630 ms | 2510 ms | ≈12 MB |
| `compileJS` -O0 → 6.12 MB .hbc | 2650 ms | 2480 ms | – |
| `compileJS` -O → 5.85 MB .hbc | 16.8 s | 14.6 s | – |
| Load .hbc from memory buffer and run to first throw | 3–4 ms (+55–70 ms naive file read) | 3 ms | ≈1 MB (+ the 6 MB buffer) |

x64 MSVC (measured while other builds were running): lazy 1.9 s / +121 MB, eager 5.3 s / +12.7 MB, hbc 4–11 ms.
All five player variants and `botguard-interpreter.js` compile with `hermesc` at -O0 and -O (no `with`, no syntax rejects).
Takeaway: lazy mode is fastest to first execution but holds ~80 MB on a 32-bit build for this file — a concern on a
256 MB device; eager compile is ~2.5 s on this desktop CPU and small afterwards; a cached `.hbc` loads in milliseconds.
`.hbc` is about 2× the source size. Timings are from a shared machine, treat them as ±20 %.

Micro-benchmark (`hermes.exe`, interpreter only): fib(30) 237 / 226 / 128 ms, property+string loop 324 / 260 / 215 ms,
sort 300k 832 / 624 / 542 ms for i686-MSVC / i686-clang-cl / x64-MSVC (node 24 with JIT: 16 / 75 / 157 ms).

## 5. Language smoke test (i686)

File: `harness\smoke\hermes\smoke.js` (+ `with_toplevel.js`, `eval_local_sloppy.js`, `tostring_file.js`).
Logs: `logs\hermes-smoke-x86-msvc.log` (defaults), `…-xflags.log` (`-Xes6-block-scoping -Xasync-generators -Xenable-tdz`),
`logs\hermes-smoke-x86-clangcl.log`, `logs\hermes-smoke-x64-msvc.log`. PASS/FAIL lines are identical across the three builds.
Default flags: **86 pass / 23 fail of 109**. The same file under node 24: 109/109.

| Area | Result | Evidence (actual output) |
|---|---|---|
| Indirect / global eval (`(0,eval)(src)`, defines global var/function, completion value, 20k-statement source, SyntaxError catchable) | PASS | `42`, `7`, `42`, `10`, `199990000`, `SyntaxError` |
| Direct eval of global-only code inside a function | PASS | `42` (+ compile warning "Direct call to eval(), but lexical scope is not supported") |
| Direct eval **reading a local / parameter** | **FAIL** | `ReferenceError: Property 'loc' doesn't exist`, `Property 'p' doesn't exist` |
| Direct eval **writing a local** | **FAIL** | local stays `1`; sloppy mode silently creates global `loc = 99`; strict mode throws ReferenceError |
| Direct eval seeing `this` / `arguments` of caller | **FAIL** | `undefined` / `ReferenceError: Property 'arguments' doesn't exist` |
| Closure created by direct eval capturing a local | **FAIL** | resolves to a global of that name instead |
| `var` declared by direct eval | PASS (but it becomes a global, not a function-local) | `3` |
| Top-level `let/const/class` of a script visible to eval | **FAIL** | `ReferenceError: Property 'topLet' doesn't exist` (top-level `var` is visible) |
| `new Function(...)`, `Function(...)`, default/rest params, sees globals, `this` is global, GeneratorFunction / AsyncFunction constructors | PASS | `42`, `7`, `41`, `true`, `4`, `[1,2]`, `function` |
| `Function.prototype.toString` returns source | **FAIL** by default | `function namedFn(a0, a1) { [bytecode] }`; arrow → `function (a0) { [bytecode] }`; class → `function Foo(a0) { [bytecode] }`; `new Function` → `function anonymous(a0, a1) { [bytecode] }` |
| `toString` with `'show source'` directive (in the function, or at the top of an eval'd program / `new Function` body) | PASS | `function shown(a, b) { 'show source'; return a + b; }`, `function inner(z){return z}` |
| `toString` of natives; `.name`, `.length` | PASS | `function max() { [native code] }`, `namedFn`, `2` |
| `with` statement | **FAIL** | file: compile error `with statement is not supported` (whole file rejected, also with `-lazy`); eval / `new Function`: `SyntaxError: 1:27:with statement is not supported` |
| `Symbol.unscopables`, `Symbol.species` | **FAIL** | both `undefined` |
| Promise statics, `queueMicrotask`, microtask ordering | PASS | `["sync","micro1","qm","micro2"]` |
| async/await, `for await` over array of promises | PASS | `["a1","sync-after-call","a2:5","caught:rej","all:1,2","fa"]` |
| Async generators (`async function*`) | **FAIL** by default; PASS with `-Xasync-generators` / `RuntimeConfig::withEnableAsyncGenerators(true)` | `SyntaxError: 1:2:async generators are unsupported` |
| RegExp lookbehind (pos/neg), named groups, `\k<name>`, `$<name>`, flags s/u/y/d, `\p{Lu}`, `matchAll` | PASS | `42`, `2`, `["2026","12"]`, `[a]-[b]`, `[1,2]` |
| RegExp `v` flag | **FAIL** | `SyntaxError: Invalid regular expression: Invalid flags` |
| ArrayBuffer, all 11 typed arrays, DataView, TextEncoder/TextDecoder | PASS | `[222,239,4022250974,true]` |
| Resizable ArrayBuffer / `transfer`; SharedArrayBuffer / Atomics | **FAIL** (absent) | `undefined` |
| Proxy (all traps tried, revocable), Reflect (13 methods) | PASS | `["get:a","set:b","has:a","del:a","keys"]` |
| Property descriptors, freeze/seal, strict readonly write | PASS | |
| BigInt (arithmetic, typed arrays, mixing → TypeError) | PASS | `18446744073709551617` |
| Deep recursion: RangeError catchable, VM survives, finally-unwinding through 5000 frames | PASS | depth reached 9355 (shell, 10 MB stack) / 10918 (jsitest); `Maximum call stack size exceeded` |
| Date (UTC/ISO/parse/now/local tz), Math.random, Math.*, JSON (reviver, replacer, errors) | PASS | `2026-12-06T12:34:56.789Z`; `GMT+0200` detected |
| `performance.now` | **FAIL** (absent in shell and bare JSI) | host must provide |
| Labelled break/continue, getters/setters, `__defineGetter__`, `__proto__`, Symbols, well-known symbols honoured, generators (yield*/return/throw) | PASS | |
| Classes: inheritance, static, super, **private fields/methods/`#x in`**, public fields, static blocks, extending Array/Error | PASS | `[12,true,false]`, `[1,2,3]` |
| TDZ (`let` read before init) | **FAIL** by default (reads `undefined`) | `-Xenable-tdz` fixes it for the file being compiled only; not exposed in `RuntimeConfig`, does not reach eval'd code |
| `const` reassignment | deviates | rejected at compile time (`SyntaxError`) instead of a runtime `TypeError` |
| **Per-iteration `let` binding in loops** | **FAIL by default** → `[3,3,3]`; PASS with `-Xes6-block-scoping` / `RuntimeConfig::withES6BlockScoping(true)` → `[0,1,2]` | |
| Block shadowing, block functions, destructuring, spread, optional chaining, `??=`, numeric separators, tagged templates | PASS | |
| Sloppy `arguments` ↔ parameter aliasing | **FAIL** | `1` (expected `9`) |
| `fn.caller` in sloppy code | deviates | throws `TypeError` (V8 returns the caller) |
| Map/Set/WeakMap/WeakRef/FinalizationRegistry, modern Array/String methods, `atob/btoa/escape/unescape`, `Error.captureStackTrace`, stable sort, `fromCharCode.apply` with 60k args | PASS | |
| `structuredClone`, `URL` | **FAIL** (absent) | host/polyfill |
| `setTimeout` | present in `hermes.exe` only; **absent in a bare JSI runtime** | host must provide timers |

Consequences for the real workloads (analysis, **[inferred]** except the grep counts which were run):
* The es6 player variant contains 1020 `for(let …` loops; closures capturing the loop variable would see the last value
  under default settings. Turn on `withES6BlockScoping(true)` (it also applies to eval/`new Function` code — `eval.cpp` reads
  `runtime.hasES6BlockScoping()`), or load the non-es6 variant (0 `let`).
* None of the 3 player variants scanned contain `with(`, `eval(` or `new Function(` as literal text; `.toString()` appears
  ~200–230 times, so `[bytecode]` bodies and renamed parameters (`a0, a1`) are visible to any code that inspects function
  source. The only switch is the per-function / per-program `'show source'` directive — the host can prepend
  `'show source';` to a downloaded script (worked for an eval'd program in the test). Not tried on the 3 MB player; memory
  cost unknown.
* BotGuard-style code that relies on direct eval seeing locals, `with`, or sloppy `arguments` aliasing will misbehave;
  not tested against the real BotGuard VM here (it needs a DOM shim).

## 6. Embedding (JSI) — `harness\smoke\hermes\jsitest.cpp`

Build: `harness\smoke\hermes\build-jsitest.cmd <x86|x64> [-clangcl]` (static link of `hermesvm_a.lib`, `hermesNapi.lib`,
`hermesVMRuntime.lib`, `hermesapi.lib`, `hermesPublic.lib`, `boost_context.lib`, `jsi.lib`, `compileJS.lib`; the host must
be compiled with the same `HERMESVM_*` defines as the library). Logs: `logs\hermes-jsitest-{x86-msvc,x86-clangcl,x64-msvc}.log`.

| Need | API | Verified result (i686 unless noted) |
|---|---|---|
| Create runtime | `facebook::hermes::makeHermesRuntime(const hermes::vm::RuntimeConfig&)` (`hermes/hermes.h`) | ok |
| Evaluate source from disk | `jsi::Runtime::evaluateJavaScript(std::shared_ptr<const jsi::Buffer>, sourceURL)`; or `prepareJavaScript` + `evaluatePreparedJavaScript` | ran `smoke.js`: 85/109 (one fewer than the shell: no `setTimeout`) |
| Host function | `jsi::Function::createFromHostFunction(rt, PropNameID::forAscii(rt,"name"), argc, lambda)` + `rt.global().setProperty` | `nativeAdd(40,2)` → 42; throwing `jsi::JSError` from native surfaces as a JS exception |
| Microtasks | `jsi::Runtime::drainMicrotasks()` (queue is on by default: `RuntimeConfig::withMicrotaskQueue`), `queueMicrotask` | returns `true`, promise continuations ran |
| Heap limit | `RuntimeConfig::Builder().withGCConfig(GCConfig::Builder().withInitHeapSize(n).withMaxHeapSize(n).build())` | see OOM below |
| Heap stats | `rt.instrumentation().getHeapInfo(true)` → `hermes_heapSize`, `hermes_allocatedBytes`, `hermes_externalBytes`, `hermes_mallocSizeEstimate`, `hermes_numCollections`, `hermes_va`, …; `instrumentation().collectGarbage(cause)`; JS: `HermesInternal.getRuntimeProperties()` | fresh: heapSize 8 MB, allocated 0.21 MB; 200k objects: 15.3 MB allocated / 21 MB heap; after GC: 0.15 MB / 16 MB |
| Interrupt | `IHermes::watchTimeLimit(ms)` / `unwatchTimeLimit()`; `IHermes::asyncTriggerTimeout()` from any thread; needs `RuntimeConfig::AsyncBreakCheckInEval` (default true) or `emitAsyncBreakCheck` when precompiling | `while(true){}` stopped after 302 ms with `jsi::JSError: Javascript execution has timed out.`; **not catchable by JS `try/catch`**; works inside `new Function` code; other-thread trigger 207 ms; runtime usable afterwards |
| Compile to bytecode | `hermes::compileJS(src, url, bytecodeOut, optimize, emitAsyncBreakCheck, diagHandler)` (`hermes/CompileJS.h`, lib `compileJS`); or `hermesc -emit-binary -out x.hbc x.js` | ok |
| Load bytecode | same `evaluateJavaScript` / `prepareJavaScript` — bytecode is auto-detected; `IHermesRootAPI::isHermesBytecode`, `getBytecodeVersion`, `hermesBytecodeSanityCheck` via `jsi::castInterface<IHermesRootAPI>(makeHermesRootAPI())` | ok, timings in §4 |
| Fatal handler | `IHermesRootAPI::setFatalHandler(void(*)(const std::string&))` | installed; never fired in these builds |
| Destroy / recreate | `std::unique_ptr<HermesRuntime>::reset()` | 100 cycles, numbers in §4 |

OOM behaviour (max heap 32 MB, build with `HERMESVM_EXCEPTION_ON_OOM=ON`):
* JS object allocation past the limit: **C++ exception `hermes::vm::JSOutOfMemoryError`** (a `std::runtime_error`,
  "Max heap size was exceeded …") propagates out of `evaluateJavaScript` after ~0.2–0.5 s. JS `try/catch` does **not** see
  it. The process survives; destroying the runtime returns memory (private 42.8 → 1.2 MB) and a new runtime works.
  Reusing the same runtime: on i686 (both compilers) the next evaluate threw the same error again; on x64 it happened to
  work. Treat the runtime as dead after OOM.
* String doubling: catchable JS `RangeError: Cannot allocate an external string primitive.` at 32M chars; runtime fine.
* **ArrayBuffers are not bounded by `MaxHeapSize`.** With a 32 MB limit the i686 build allocated 242 × 8 MB (private bytes
  1959 MB) before `RangeError: Cannot allocate a data block for the ArrayBuffer` (address space exhausted); x64 allocated
  all 400 × 8 MB (3.2 GB committed) with no error. On a 256 MB device the host needs its own cap on external memory.
* With the default `HERMESVM_EXCEPTION_ON_OOM=OFF` the same condition calls `hermes_fatal("OOM")` → fatal handler → abort
  **[inferred from `lib/VM/GCBase.cpp` `GCBase::oom`; that configuration was not built]**.

Stack overflow:
* JS recursion: `RangeError: Maximum call stack size exceeded` at depth 10918, catchable in JS, arrives in C++ as
  `jsi::JSError` if uncaught; runtime usable afterwards.
* JS → host function → JS recursion: `RangeError: … (native stack depth)` at depth 271 (MSVC) / 531 (clang-cl) with a 1 MB stack.
* Source with 100000 nested parentheses: clean `jsi::JSINativeException: Compiling JS failed: 1:511:Too many nested
  expressions/statements/declarations` on i686 with a 1 MB stack. **On x64 with the default 1 MB main-thread stack the
  process died without any message (exit 127 under bash) at this step**; after `editbin /STACK:10000000` (what `hermes.exe`
  itself is linked with) it reported the same clean error. Give the JS thread a large stack (≥ 8–10 MB) on every target.

Node-API: present in this tree (`API/napi`, README says Node-API v10, implemented on VM internals, not on JSI; needs a
host-provided `hermes_napi_host` for async work). `HERMES_ENABLE_NAPI=ON` by default and `hermesNapi.lib` is linked into
`hermesvm.dll`/`hermes.exe`. It compiled on all three builds; **I did not write or run a Node-API client**, and its test
addons are what broke the Ninja configure (fix 1). There is also a C ABI in `API/hermes_abi` (not examined).

## 7. shermes (native AOT)

Verified on i686 Windows:
* `shermes.exe` builds with both compilers and `shermes -emit-c` produces C.
* Its built-in driver fails: it invokes the configured `SHERMES_CC` (= `cl.exe`) with GNU flags →
  `cl : Command line error D8021 : invalid numeric argument '/Wl,-rpath'`.
* MSVC cannot compile the generated C at all: `sh_legacy_value.h(216): error C2099: initializer is not a constant`,
  `error C2133: 's_source_locations': unknown size`.
* Workaround that works: `shermes -emit-c -O` then `clang -m32 -O2 … -lshermes_console -lhermesvm`
  (`harness\smoke\hermes\shermes-aot-win.cmd`, sample `aot-sample.js`). Result: a 90 KB exe that needs `hermesvm.dll` +
  `shermes_console.dll`; fib(32) 237 ms native vs 710 ms in the interpreter (same machine, same moment).
* `eval` and `new Function` still work inside the AOT binary (`3`, `5`) because it links the full `hermesvm`.
* Not tried: `-static-link`, typed (Flow/TS-annotated) mode, loading an AOT unit into our own host
  (`IHermes::evaluateSHUnit(SHUnitCreator)` exists for that).

Role: AOT is only for code we own and ship (harness, DOM shims, polyfills) — it needs a C compiler at build time and
produces machine code. Downloaded scripts (player JS, BotGuard) must go through the runtime compiler + interpreter
(`hermesvm`, not `hermesvmlean`), optionally cached as `.hbc`. `-emit-c` + the target's cross gcc/clang is the natural route
for ARM32 **[inferred]**.

## 8. Porting notes

ARM32 Linux **[all inferred — nothing was cross-compiled]**:
* Toolchain: C++17 with GCC/Clang (C++20 is only forced for MSVC). Exceptions/RTTI are off for the VM, on for JSI/API.
* Host tools: `hermesc`/`shermes` are needed at build time (internal JS and extensions are compiled to bytecode during
  the build), so cross builds first build host compilers and pass `-DIMPORT_HOST_COMPILERS=<host-build>/ImportHostCompilers.cmake`
  (`doc/CrossCompilation.md`).
* Use `HERMESVM_HEAP_HV_MODE=HEAP_HV_PREFER32` (what Android ships) and consider a smaller `HERMESVM_LOG_HEAP_SEGMENT_SIZE`
  than 22 to cut the ~8 MB minimum committed heap (smaller segments lower the max properties per object).
* 32-bit builds get the incremental, not concurrent, Hades GC (seen on i686).
* Unicode: non-Apple/Android POSIX builds use ICU for collation/normalisation/case mapping unless `-DHERMES_UNICODE_LITE=ON`
  (which stubs them). Intl has no Linux backend.
* Boost.Context is vendored and assembles per-arch `fcontext` code; `-DHERMES_ALLOW_BOOST_CONTEXT=0` is the fallback.
* There are `armhf/` and `aarch64/` directories in the tree (not examined).
* Set the JS thread's stack size explicitly (see the x64 crash above) and cap ArrayBuffer memory in the host.
* Prefer GCC/Clang: computed-goto dispatch was ~5–25 % faster than the MSVC switch interpreter here.

Old Apple OS (iOS 4–7 era) **[inferred]**: not realistic without major work. The code base requires C++17 (C++20 on
MSVC), `<atomic>`/`<thread>`/`thread_local`, and a modern libc++; iOS 4–6 toolchains predate usable C++11 libc++
(libc++ deployment starts at iOS 5, C++17 library support effectively needs iOS 9–12 era SDKs), and armv6/armv7 targets
would need a modern clang with an old deployment target plus a statically linked libc++. Upstream's podspec targets
recent iOS only. A C-only or C++03/11 engine is the practical choice for those devices.

## 9. Tools downloaded

None. Only the Hermes git clone (`engines\hermes`, vendored deps included: llvh, boost context, dtoa, zip).

## 10. File index

* `scripts\build-hermes-win.cmd` — build script
* `patches\hermes\0001-windows-clangcl-and-napi-test-importlib.diff` — the four small CMake fixes
* `harness\smoke\hermes\` — `smoke.js`, `with_toplevel.js`, `eval_local_sloppy.js`, `tostring_file.js`, `jsitest.cpp`,
  `build-jsitest.cmd`, `shermes-aot-win.cmd`, `aot-sample.js`
* `logs\hermes-*.log`
* `build\hermes\{x86,x86-clangcl,x64}\{bin,lib,jsitest}`
