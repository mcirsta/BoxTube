# JavaScriptCore (WebKit, JSCOnly port) - native Windows build notes

Legend: **[RUN]** = verified by running on this machine. **[SRC]** = read from source at the pinned commit, not executed. **[INF]** = inference.

## 1. Source

- Repo: https://github.com/WebKit/WebKit, checkout in `C:\proj\BoxTube\engines\webkit`
- Commit: `5b429432ab0807b1e2fffd9d555937018b17a446` (2026-12-06, main)
- Clone: `git clone --depth 1 --filter=blob:none --sparse`, then
  `git sparse-checkout set Source/JavaScriptCore Source/WTF Source/bmalloc Source/cmake Source/ThirdParty/capstone Source/ThirdParty/unifdef Source/WebGPU Tools/Scripts Tools/TestWebKitAPI Tools/glib`
  (`Source/WebGPU` is required: `Source/CMakeLists.txt:28` does an unconditional `add_subdirectory(WebGPU)`.) Checkout is about 350 MB.
- Local patches (3 files), kept as diffs in `patches\jsc\` (apply with `git apply` from the webkit root):
  - `0001-windows-forwarding-headers-instead-of-symlinks.diff` - needed for every Windows build on a machine without symlink privilege (see 3.1).
  - `0002-i686-windows-no-builtins-lib-and-size_t-min.diff` - needed for i686 only.

## 2. Tools downloaded (all into `C:\proj\BoxTube\tools`)

| Tool | Version | URL | SHA-256 |
|---|---|---|---|
| ICU4C Win64 binaries | 79.1 | https://github.com/unicode-org/icu/releases/download/release-79.1/icu4c-79.1-Win64-MSVC2026.zip | c4ae1cbadb4187007f76f8b1bcf3a10deb699395ab3c74df01362bfdfa0f1ac2 |
| ICU4C Win32 binaries | 79.1 | https://github.com/unicode-org/icu/releases/download/release-79.1/icu4c-79.1-Win32-MSVC2026.zip | c5fe98270549d9b8f5f5cad339facdc8a589cc8666dfbc47c6a1c75d2044b44a |
| RubyInstaller (no devkit) | 4.0.10-1 x64 | https://github.com/oneclick/rubyinstaller2/releases/download/RubyInstaller-4.0.10-1/rubyinstaller-4.0.10-1-x64.7z | 0d8f693bb4027378d2c92c285c0bb405f9825623bfbf2caad0d52acabbd4978c |
| 7zr.exe (only to unpack the Ruby .7z) | 26.04 | https://www.7-zip.org/a/7zr.exe | 256feca8e274e5da655e2a284fabafd9f554365eb164862089dacd4e8276d282 |

Extracted to `tools\icu\x64`, `tools\icu\x86`, `tools\ruby`, `tools\7zr`; archives are in `tools\_dl`.

Not needed: gperf (only when `ENABLE_WEBCORE`), Strawberry Perl (Git-for-Windows `/usr/bin/perl` 5.42 with JSON::PP works), vcpkg.
Used from the machine: clang-cl 22.1.3 (VS 18 BuildTools LLVM), cmake, ninja, `tools\python`.

### ICU

- JSCOnly hard-requires ICU: `find_package(ICU 70.1 REQUIRED COMPONENTS data i18n uc)` (`Source/cmake/OptionsJSCOnly.cmake:113`).
- The Windows 10 in-box ICU is not usable here: `C:\Windows\System32\icu.dll` on this build (19044) is ICU **64.2** [RUN: file version], below the 70.1 minimum. Not attempted further. [INF] Newer Windows ships a newer icu.dll, but the SDK `icu.h` exposes only the C API, so that would need its own investigation.
- Lightest working route: the official ICU4C prebuilt zips plus `-DICU_ROOT=...`. CMake's FindICU found them without help.
- Runtime DLLs: `icuuc79.dll`, `icuin79.dll`, `icudt79.dll` (the build script copies them next to `jsc.exe`).
- Trimmed data [INF, not done]: `icudt79.dll` is the full 33.5 MB data set. ICU's data build tool supports filter files (drop locales, converters, break iterators), which normally brings this down to a few MB for an English-only set, but that means building ICU data from source. For the ARM target ICU must be cross-built anyway, so the filter belongs there.

## 3. Build

Script: `scripts\build-jsc-win.cmd <variant> [configure|build|all] [targets]` (default target `jsc`; env `JOBS` default 12, `NINJA_ARGS`, `JSC_EXTRA_CMAKE`).
Output: `C:\proj\BoxTube\build\jsc\<variant>\{bin,lib}`. The script does not apply the patches; apply them once after cloning.
Do not edit the script while a build is running (cmd re-reads it; this broke the tail of one run here, see `logs\jsc-x64-cloop-build2.log`).

Common CMake options:
`-G Ninja -DPORT=JSCOnly -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DENABLE_STATIC_JSC=ON -DDEVELOPER_MODE=OFF -DENABLE_API_TESTS=OFF -DUSE_SYSTEM_UNIFDEF=OFF -DICU_ROOT=<tools\icu\arch> -DPERL_EXECUTABLE=... -DRuby_EXECUTABLE=... -DPython_EXECUTABLE=...`

| Variant | Extra options | Tiers | Malloc | Status |
|---|---|---|---|---|
| `x64-jit` | none (defaults) | asm LLInt + Baseline + DFG + FTL, WebAssembly on | libpas (bmalloc) | built, runs [RUN] |
| `x64-nojit` | `-DENABLE_JIT=OFF -DENABLE_DFG_JIT=OFF -DENABLE_FTL_JIT=OFF -DENABLE_WEBASSEMBLY=OFF -DENABLE_WEBASSEMBLY_BBQJIT=OFF -DENABLE_WEBASSEMBLY_OMGJIT=OFF -DENABLE_SAMPLING_PROFILER=OFF` | asm LLInt only | libpas | built, runs [RUN] |
| `x64-cloop` | as nojit plus `-DENABLE_C_LOOP=ON` | CLoop (portable C++ interpreter) | libpas | built, runs [RUN] |
| `x86-cloop` (i686) | as cloop plus `-DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 -DUSE_SYSTEM_MALLOC=OFF -DUSE_MIMALLOC=ON`, vcvars `x64_x86`, x86 ICU | CLoop | mimalloc | built, runs [RUN] |

Static JSC (`ENABLE_STATIC_JSC=ON`) works on Windows for all four.

### 3.1 Problems hit and remedies

1. **Symlink privilege.** `WEBKIT_SYMLINK_FILES` (`Source/cmake/WebKitMacros.cmake`) uses `cmake -E create_symlink` for `JavaScriptCore/PrivateHeaders`. Without admin or Developer Mode this fails: `failed to create symbolic link ... A required privilege is not held by the client.`
   - Plain copy: fails with `error: redefinition of 'JSOpcodeTraits'` etc., because `#pragma once` no longer dedups a header reached via two paths.
   - Hard link: same redefinition errors [RUN]. [INF] clang identifies files by final path on Windows, so hard links count as different files.
   - Working fix (patch 0001): generate one-line forwarding headers (`#include "<absolute source path>"`).
2. **One clang-cl crash** (`Exception Code: 0xC0000005` while compiling `WTF/wtf/text/icu/UnicodeExtras.cpp`, `logs\jsc-x64-cloop-build.log`). Not reproducible: the same file compiled in the other three variants and on re-run.
3. **CLoop compile time.** `llint/LowLevelInterpreter.cpp` takes about 10-12 minutes single-threaded at /O2 in CLoop mode.
4. i686-specific items: see section 7.

## 4. Smoke test

`harness\smoke\jsc\smoke.js` - 16 checks: eval, new Function, Function.prototype.toString source text, regex lookbehind / named groups / `\p{}` / sticky / dotAll, typed arrays + DataView, Proxy/Reflect, BigInt, deep recursion caught as RangeError, generators, class fields / optional chaining, WeakRef / FinalizationRegistry, Intl (ICU), JSON/Date, Promise + async/await + async generator ordering.

Result [RUN]: `SMOKE OK (16 checks)` for all four `jsc.exe` builds, for x64-jit with `--useJIT=false`, and through the C API embedder (`apitest file smoke.js`) on all four. Logs: `logs\jsc-<variant>-smoke.log`.

Shell/host facts [RUN]: bare JSC has no `setTimeout` and no `queueMicrotask` (both `undefined` in an API context; the shell has none either). `console` exists. The embedder must supply timers.

### JIT evidence [RUN] (`harness\smoke\jsc\hotloop.js`, 20 x 5M-iteration integer loop)

| Build / flags | Time |
|---|---|
| x64-jit default | 177 ms |
| x64-jit `--useDFGJIT=false` (Baseline only) | 683 ms |
| x64-jit `--useJIT=false` | 1858 ms |
| x64-nojit (asm LLInt) | 1871 ms |
| x64-cloop | 5088 ms |
| x86-cloop (i686) | 8589 ms |

`--reportCompileTimes=true` on x64-jit prints `Optimized hot#... using Baseline`, `... using DFG`, `... using FTL`, `... using FTLForOSREntry`, so all JIT tiers including FTL/B3 work on Windows x64.

## 5. Embedding via the C API

Test program: `harness\smoke\jsc\apitest.c` (plain C), built by `harness\smoke\jsc\build-apitest.cmd <variant>` to `build\jsc\<variant>\bin\apitest.exe`. Logs: `logs\jsc-<variant>-apitest.log`, `logs\jsc-x64-jit-oom.log`.

### 5.1 How to link a C/C++ host against the built static JavaScriptCore [RUN]

- Compiler: clang-cl (WebKit no longer supports cl.exe), `/MD`.
- Include paths: `build\jsc\<variant>\JavaScriptCore\Headers` (public: `<JavaScriptCore/JavaScript.h>`) and `build\jsc\<variant>\JavaScriptCore\PrivateHeaders` (`<JavaScriptCore/JSContextRefPrivate.h>`, `<JavaScriptCore/JSBasePrivate.h>`). With patch 0001 the private headers are forwarding stubs that point into `engines\webkit\Source`, so the source tree must stay in place.
- Define: `STATICALLY_LINKED_WITH_JavaScriptCore` (otherwise `JS_EXPORT` becomes `dllimport`), plus `WIN32`.
- Libraries, in this order: `lib\JavaScriptCore.lib lib\WTF.lib lib\bmalloc.lib`, then `icudt.lib icuin.lib icuuc.lib` (from `tools\icu\x64\lib64` or `tools\icu\x86\lib`), then `DbgHelp.lib shlwapi.lib synchronization.lib winmm.lib ws2_32.lib shell32.lib ole32.lib advapi32.lib user32.lib kernel32.lib` (plus `psapi.lib` only for the test's memory counters).
- x64 only: `<VS>\VC\Tools\Llvm\x64\lib\clang\22\lib\windows\clang_rt.builtins-x86_64.lib`.
- mimalloc builds (x86-cloop) only: also link `build\jsc\x86-cloop\Source\bmalloc\mimalloc\mimalloc\CMakeFiles\mimalloc-obj.dir\src\static.c.obj` and `bcrypt.lib`. The mimalloc object is not inside any `.lib`; without it you get `undefined symbol: _mi_malloc` etc.
- Runtime: `icuuc79.dll icuin79.dll icudt79.dll` next to the exe.
- `jsc.exe` is linked with `/STACK:8388608`; `apitest.exe` deliberately uses the default 1 MB stack.
- A C++ host using JSC internals (e.g. the bytecode cache) additionally needs the WebKit compile flags and defines. Not done here.

### 5.2 Findings

| Topic | API / mechanism | Result |
|---|---|---|
| Evaluate file from disk | read file, `JSStringCreateWithUTF8CString`, `JSEvaluateScript(ctx, src, NULL, url, 1, &exc)` | [RUN] works |
| Native callback | `JSObjectMakeFunctionWithCallback` + `JSObjectSetProperty`; throw by setting `*exception` (`JSObjectMakeError`) | [RUN] `nativeAdd(40,2)` gives 42; the exception is catchable in JS |
| Microtasks without a run loop | No pump API is needed. The queue is drained when the outermost API call releases the JS lock (`JSLock::willReleaseLock` calls `vm.drainMicrotasks()`, `runtime/JSLock.cpp:308`) | [RUN] inside the script the log is `sync`; immediately after `JSEvaluateScript` returns it is `sync,then1,await,then2`; same after `JSObjectCallAsFunction`. Timers must come from the host. |
| Setting JSC options from an embedder | environment `JSC_<optionName>=value`, read once at first JSC initialisation (`runtime/Options.cpp`, `overrideOptionWithHeuristic` using `getenv`) | [RUN] `JSC_useJIT=false` changed apitest behaviour (loop iteration counts) |
| Heap limit | There is no hard JS heap limit option. `gcMaxHeapSize` is only a GC trigger threshold (`heap/Heap.cpp:2361`). `maxHeapSizeAsRAMSizeMultiple` only gates large (precise) allocations (`heap/CompleteSubspace.cpp:132`). `forceRAMSize` changes the RAM size used by GC growth heuristics (`heap/Heap.cpp:291`). | [SRC]; [RUN] `JSC_gcMaxHeapSize=16MB` did not prevent the crash below |
| OOM, many small objects | process commit capped at 1024 MB with a job object | [RUN] **process abort**, exit 127: `ASSERTION FAILED: MemoryExhaustion: Crash intentionally because memory is exhausted.` at `heap\LocalAllocator.cpp(167)`. Same on x64-jit, x64-cloop and x86-cloop. Not catchable. |
| OOM, strings / ArrayBuffer / typed arrays | same cap | [RUN] catchable `RangeError: Out of memory`; context usable afterwards. String length limit hit at 2^30 or 2^29 depending on cap. |
| Typed arrays, uncapped x64 | | [RUN] 14471 x 8 MB `Float64Array` raised commit charge to 116 GB before the RangeError: zero-filled buffers are committed but not touched. Run OOM tests only with a cap. |
| Stack limit | `RangeError: Maximum call stack size exceeded.` Options `maxPerThreadStackUsage` (default 5 MB), `reservedZoneSize` (64 KB), `softReservedZoneSize` (128 KB) | [RUN] with a 1 MB host stack: depth about 9500 on x64-jit and x64-nojit; 63895 on both CLoop builds (CLoop keeps JS frames on its own stack) |
| Interrupting `while(true){}` | `JSContextGroupSetExecutionTimeLimit(group, seconds, callback, ctx)` / `JSContextGroupClearExecutionTimeLimit` (`JSContextRefPrivate.h`) | [RUN] works on all four variants, including inside FTL-compiled code: `JSEvaluateScript` returns NULL with exception `JavaScript execution terminated.` after about 315 ms for a 0.3 s limit. Script `try/catch` does not catch it (`finally` state unchanged). Context stays usable. |
| Time-limit quirk | callback returns `false` to grant another period | [RUN] the watchdog is **not** re-armed and the script runs forever (process had to be killed; reproduce with `APITEST_NO_REARM=1 apitest timeout 1`). [SRC] `Watchdog::shouldTerminate` (`runtime/Watchdog.cpp`) skips `startTimer` because `callbackAlreadyStartedTimer = (m_cpuDeadline != noTimeLimit)` is always true. Workaround [RUN]: call `JSContextGroupSetExecutionTimeLimit` again inside the callback before returning false; then the second callback fires and termination happens at about 1010 ms for 2 x 0.5 s. A NULL callback is unaffected. |
| Bytecode cache | Shell: `jsc --diskCachePath=<dir>` | [RUN] wrote `8755633-...smoke.js.bytecode-cache` (51 KB); second run passes. Whether the second run actually loaded from the cache was not measured. |
| Bytecode cache from the API | | [SRC] Not reachable from the C API: `JSScriptRefPrivate.h` has no cache functions; the only API-level cache is the Objective-C `JSScript` (Cocoa). A static-lib C++ host could reuse what `jsc.cpp` does (a `SourceProvider` overriding `cachedBytecode()` / `commitCachedBytecode()`, `JSC::generateProgramBytecode`, `JSC::encodeCodeBlock`, all `JS_EXPORT_PRIVATE`). Not tried. |
| Heap statistics | `JSGetMemoryUsageStatistics(ctx)` (`JSBasePrivate.h`) returns `heapSize, heapCapacity, extraMemorySize, objectCount, protectedObjectCount, globalObjectCount, protectedGlobalObjectCount, objectTypeCounts` | [RUN] 200k live objects: heapSize 13.5 MB, capacity 19.4 MB, objectCount 393831 |
| Forcing a GC | `JSGarbageCollect(ctx)` is only a hint: heapSize was unchanged right after it. `JSSynchronousGarbageCollectForDebugging(ctx)` is exported (`API/JSBase.cpp`) but in no installed header; declare it yourself. | [RUN] synchronous GC took heapSize from 13.5 MB to about 0.1 MB |
| 100 x VM create/destroy | `JSContextGroupCreate` / `JSGlobalContextCreateInGroup` / `JSGlobalContextRelease` / `JSContextGroupRelease` | [RUN] no growth trend, see section 6.2 |

## 6. Sizes and memory

### 6.1 Sizes (bytes) [RUN]

| | x64-jit | x64-nojit | x64-cloop | x86-cloop |
|---|---|---|---|---|
| `jsc.exe` (static, everything but ICU) | 35,857,920 | 18,600,960 | 18,482,176 | 16,950,784 |
| `apitest.exe` (C host + static JSC) | 32,626,176 | 17,144,832 | 17,034,240 | 15,828,480 |
| `JavaScriptCore.lib` | 741,777,970 | 364,501,930 | 365,215,140 | 362,394,272 |
| `WTF.lib` | 46,391,426 | 46,394,154 | 46,394,154 | 42,399,334 |
| `bmalloc.lib` | 9,731,062 | 9,732,086 | 9,732,086 | 1,328,008 (+ mimalloc object) |

The `.lib` sizes are unstripped archives with debug info (`/Zi`) and are not deployment sizes; the linked exe is the meaningful number. No JavaScriptCore DLL was built (static only). No size tuning was attempted (no LTO, no `/OPT:ICF`, Intl and the inspector are still compiled in).

ICU runtime DLLs: x64 `icudt79.dll` 33,561,088, `icuin79.dll` 3,868,672, `icuuc79.dll` 2,884,096 (40.3 MB total). x86: 33,560,576 / 3,300,352 / 2,215,936 (39.1 MB total).

### 6.2 Process memory [RUN]

`apitest idle` = one context, `1` evaluated. `jsc.exe` sampled externally 2.5 s into `idle.js` (`harness\smoke\jsc\measure-idle.ps1`).

| | x64-jit | x64-nojit | x64-cloop | x86-cloop |
|---|---|---|---|---|
| Embedder idle, working set | 13.1 MB | 10.6 MB | 10.7 MB | 10.4 MB |
| Embedder idle, private bytes | 275.4 MB | 275.1 MB | 275.2 MB | **8.2 MB** |
| `jsc.exe` idle, working set / private | 22.4 / 282.7 MB | 18.4 / 282.1 MB | 18.5 / 282.3 MB | 18.2 / 15.3 MB |
| After 100 VM create/destroy (WS / private) | 21.6 / 268.0 MB | 13.6 / 266.6 MB | 13.6 / 266.6 MB | 13.6 / 11.8 MB |
| After 100 contexts in one VM, group released (WS / private) | 21.9 / 248.3 MB | 14.1 / 256.8 MB | 14.1 / 256.9 MB | 31.3 / 34.2 MB |
| 200k small objects live (WS / private) | 51.1 / 276.0 MB | 40.6 / 268.8 MB | 45.5 / 273.9 MB | 40.6 / 46.2 MB |

VM churn: working set and private bytes are flat between iteration 10 and 100 on every variant, so there is no per-VM leak. On x86-cloop (mimalloc), memory from the 100-contexts-in-one-VM run was not returned to the OS within 2 s (31 MB working set stays).

### 6.3 The ~275 MB private bytes on the x64 builds

- It is commit charge, not touched memory: working set is about 11 MB.
- [RUN] `apitest idle` lists the committed private regions of 4 MB or more: 128 + 32 + 32 + 64 + 16 MB, all `PAGE_READWRITE`, identical on x64-nojit and x64-cloop; x64-jit has the same 128/32/64/16 with one 32 MB block split. Sum about 272 MB.
- It is not JIT memory: the non-JIT builds show the same regions, and `JSC_useJIT=false` does not change it.
- [INF from SRC] These are libpas (bmalloc) heap reservations: on Windows `pas_page_malloc.c:282` allocates with `MEM_COMMIT | MEM_RESERVE`, so address space that would be a lazy mmap elsewhere is charged as commit. This attribution is not confirmed by a stack trace.
- [RUN] No runtime option tried reduces it (see section 10.3 for the build-time fix that does): `JSC_useGigacage=false`, `JSC_structureHeapAddressBits=30`, `JSC_jitMemoryReservationSize=1048576`, `bmalloc_Malloc=1`, `GIGACAGE_ENABLED=0` all left private bytes at 275.1 MB.
- [RUN] What does remove it is the allocator choice at build time: the i686 build with `-DUSE_SYSTEM_MALLOC=OFF -DUSE_MIMALLOC=ON` idles at 8.2 MB private. [INF] The same switch on x64 should behave alike; not built. 32-bit non-Windows targets default to `USE_SYSTEM_MALLOC=ON` (`WebKitFeatures.cmake`), so the ARM target would not use libpas by default.

## 7. 32-bit status

### 7.1 Upstream state [SRC + GitHub commit history]

- ARMv7 JIT removed: commit `857bd4334690edda28e6f535e2f828dbc5064c4d`, 2026-08-01, "[armv7] Remove ARMv7 JIT support", bug 320416, 318389@main: "ARMv7 runs on CLoop now. We remove all 32-bit jit references". This deleted `assembler/MacroAssemblerARMv7.h` and `offlineasm/arm.rb`.
- 32-bit JSValue encoding removed: commit `29ceb3c03de31db81c3c7df2079a32c09f245967`, 2026-08-02, "Remove 32-bit JSValues", bug 320803, 318393@main: "32-bit JSValues aren't actually needed for cloop". This deleted `llint/LowLevelInterpreter32_64.asm`. At the pinned commit there is no `JSVALUE32_64` anywhere in `Source/JavaScriptCore`.
- Consequences at the pinned commit:
  - `PlatformEnable.h:774`: `#if !CPU(ADDRESS64)` forces `ENABLE_JIT 0`; lines 802-807 force `ENABLE_DFG_JIT 0` and `ENABLE_FTL_JIT 0`.
  - `JavaScriptCore/CMakeLists.txt:351-367`: offlineasm backends are only X86_64, ARM64, ARM64E, RISCV64, C_LOOP. There is no 32-bit asm LLInt.
  - So **every 32-bit target (ARMv7 included) is CLoop-only on current WebKit**, with 64-bit NaN-boxed values on 32-bit pointers.
- For the later ARMv7 JIT phase: the last revision with the ARMv7 JIT is the parent of `857bd433` (318388@main, 2026-08-01). The exact parent hash was not resolved (shallow clone). Whether that revision builds and how its JIT behaves is untested.

### 7.2 i686 Windows CLoop: built and runs [RUN]

It did not take a source port; current trunk still carries the x86/Windows bits needed for CLoop. Exact blockers, in the order hit:

1. `bmalloc/BPlatform.h(442)`: `#error "System malloc configuration is not supported in Windows since aligned memory cannot be freed via ::free. Use mimalloc instead"`. Cause: non-64-bit CPUs default to `USE_SYSTEM_MALLOC=ON`. Fix: `-DUSE_SYSTEM_MALLOC=OFF -DUSE_MIMALLOC=ON` (no patch).
2. `bmalloc/VMAllocate.h(420)`: `error: no matching function for call to 'min'` (`SIZE_T` is `unsigned long`, `size_t` is `unsigned int` on Win32). Fix: `std::min<size_t>(...)` (patch 0002).
3. `Source/cmake/OptionsMSVC.cmake`: `find_library(... clang_rt.builtins-x86_64 ... REQUIRED)` is unconditional for non-ARM64; the VS LLVM toolset ships no i386 builtins. Fix: skip it when `WTF_CPU_X86` (patch 0002). The link succeeds without builtins.
4. Symlink issue (patch 0001), same as x64.

Nothing else failed: 0 `FAILED` steps in `logs\jsc-x86-cloop-build.log` (run with `ninja -k 0`). Configure auto-detects `WTF_CPU_X86` from `MSVC_CXX_ARCHITECTURE_ID` and selects C_LOOP=ON, JIT=OFF by default.

Result: `build\jsc\x86-cloop\bin\jsc.exe` is `PE32 ... Intel i386`. Smoke test 16/16, and the complete apitest suite (native callback, microtasks, time limit, stack, heap stats, VM churn, OOM) behaves like x64-cloop. Hot loop 8589 ms versus 5088 ms for x64-cloop.

Not covered: the JSC test suites (JSTests was not checked out), long-running stability, WebAssembly (off in CLoop: `WEBKIT_OPTION_CONFLICT(ENABLE_WEBASSEMBLY ENABLE_C_LOOP)`).

## 8. Runtime dependency list

- `jsc.exe` or a host exe with static JSC + WTF + bmalloc (libpas or mimalloc).
- `icuuc79.dll`, `icuin79.dll`, `icudt79.dll`.
- MSVC runtime (`/MD`: vcruntime140, msvcp140, UCRT).
- System DLLs: kernel32, user32, advapi32, shell32, ole32, shlwapi, winmm, ws2_32, dbghelp, the synchronization API set; bcrypt for mimalloc builds.

## 9. File index

- Build script: `scripts\build-jsc-win.cmd`
- Patches: `patches\jsc\0001-...diff`, `patches\jsc\0002-...diff`
- Smoke/API tests: `harness\smoke\jsc\{smoke.js, hotloop.js, idle.js, apitest.c, build-apitest.cmd, measure-idle.ps1}`
- Logs: `logs\jsc-<variant>-{configure,build,smoke,apitest}.log`, `logs\jsc-x64-jit-oom.log`, `logs\jsc-x64-cloop-build2.log` (the successful cloop build; its trailing `rc=1` comes from the script being edited mid-run, after `jsc.exe` had linked)
- Binaries: `build\jsc\{x64-jit,x64-nojit,x64-cloop,x86-cloop}\bin\{jsc.exe,apitest.exe}` and `...\lib\{JavaScriptCore,WTF,bmalloc}.lib`

## 10. Slim x64 JIT variants (added 2026-12-07)

Goal: smallest-footprint x64 JIT build, as a proxy for what a forked ARMv7-JIT JSC could look like. The four original variants were not touched. All numbers below are [RUN] unless marked.

### 10.1 Variants

| Variant | Options on top of the common set | Tiers | Malloc | ICU |
|---|---|---|---|---|
| `x64-jit-mi` | `-DUSE_SYSTEM_MALLOC=OFF -DUSE_MIMALLOC=ON` | LLInt + Baseline + DFG + FTL, WebAssembly | mimalloc | 3 DLLs (40.3 MB) |
| `x64-jit-slim` | mi + `-DBOXTUBE_SLIM=ON -DENABLE_FTL_JIT=OFF -DENABLE_WEBASSEMBLY=OFF -DENABLE_WEBASSEMBLY_BBQJIT=OFF -DENABLE_WEBASSEMBLY_OMGJIT=OFF -DENABLE_SAMPLING_PROFILER=OFF -DENABLE_REMOTE_INSPECTOR=OFF`, `-DU_STATIC_IMPLEMENTATION` in C/CXX flags, `ICU_ROOT=tools\icu-static\x64` | LLInt + Baseline + DFG | mimalloc | static, minimal data embedded |
| `x64-jit-baseline` | slim + `-DENABLE_DFG_JIT=OFF` | LLInt + Baseline | mimalloc | static, minimal data embedded |

`BOXTUBE_SLIM=ON` (patch 0003) means: no `/Zi`, no `/DEBUG`, `/Gy /Gw`, link with `/OPT:REF /OPT:SAFEICF`. Plain `/OPT:ICF` was not used: upstream disables ICF because JSC compares function pointers; `SAFEICF` only folds address-insignificant sections. LTO was not tried (not cheap: full rebuild plus a long link).

Build: `scripts\build-jsc-win.cmd x64-jit-mi|x64-jit-slim|x64-jit-baseline`. The slim variants need `patches\jsc\icu-static\build-icu-static.cmd` run first (creates `tools\icu-static\x64`).

### 10.2 Results

| | x64-jit (reference) | x64-jit-mi | x64-jit-slim | x64-jit-baseline |
|---|---|---|---|---|
| `jsc.exe` | 35,857,920 | 35,921,408 | 30,912,512 | 26,546,176 |
| ICU needed at runtime | 40.3 MB DLLs | 40.3 MB DLLs | none | none |
| Total shipped (exe + ICU) | 76.2 MB | 76.2 MB | 30.9 MB | 26.5 MB |
| `apitest.exe` (C host) | 32,626,176 | 32,694,784 | 30,562,304 | 26,190,848 |
| Same host linked against ICU DLLs instead (shows the JSC+WTF share) | - | - | 24,654,848 | 20,283,392 |
| Smoke test | 16/16 | 16/16 | 15/16 (Intl check, by design) | 15/16 (Intl check, by design) |
| Hot loop | 177 ms | 157-168 ms | 391 ms | 650-682 ms |
| Tiers seen with `--reportCompileTimes` | Baseline, DFG, FTL | (not re-checked) | Baseline, DFG | Baseline |
| Embedder idle, working set / private | 13.1 / 275.4 MB | 13.6 / 18.0 MB | 12.8 / 17.9 MB | 12.8 / 17.9 MB |
| `jsc.exe` idle, working set / private | 22.4 / 282.7 MB | 23.0 / 26.0 MB | 22.3 / 25.8 MB | 21.8 / 25.8 MB |
| 200k small objects live, WS / private | 51.1 / 276.0 MB | 52.8 / 92.6 MB | 48.4 / 85.2 MB | 39.9 / 74.8 MB |
| After 100 VM create/destroy, WS / private | 21.6 / 268.0 MB | 20.2 / 50.9 MB | 19.5 / 50.8 MB | 17.2 / 50.3 MB |

- The one failing smoke check on slim/baseline is `Intl (ICU)`, which asserts German number formatting and Swedish collation. With root-only data those fall back to root (`1,234,567.5`). Nothing throws; see 10.4.
- API tests (native callback, microtasks, time limit incl. the re-arm workaround, stack limit about 9500, heap stats, churn) behave as on x64-jit for all three. Logs: `logs\jsc-x64-jit-{mi,slim,baseline}-*.log` (`jsc-x64-jit-mi-apitest.log` is before patch 0004, `jsc-x64-jit-mi-apitest-patched.log` after).
- Static ICU costs about 5.9 MB in the exe (about 2.9 MB code after `/OPT:REF`, 3.0 MB data) and replaces 40.3 MB of DLLs.
- Dropping FTL + WebAssembly + debug-info settings saves about 5 MB of JSC code; dropping the DFG another 4.4 MB. Baseline-only is still 3.2 MB larger than the interpreter-only `x64-nojit` host (17.1 MB, dynamic ICU).
- mimalloc does not return memory quickly: private bytes stay at about 50 MB after VM churn and about 81-89 MB after 100 contexts in one VM, against 18 MB at first idle.

### 10.3 The 275 MB commit: what fixed it

Two independent sources, both libpas, both specific to how libpas maps memory on Windows:

1. **libpas as the general allocator** (128 + 32 + 32 + 64 + 16 MB regions on the original builds). Fixed by `-DUSE_MIMALLOC=ON`. mimalloc + JIT on x64 builds and runs without any source change.
2. **libpas compact-heap reservation, 128 MB.** Even with mimalloc, a JIT build still uses libpas for the executable-memory heap (`jit_heap`), and `pas_compact_heap_reservation.c` maps its whole 128 MB reservation through `pas_page_malloc`, which on Windows uses `MEM_COMMIT | MEM_RESERVE`. Measured: `x64-jit-mi` without the patch idles at 146.1 MB private with one 128 MB read-write region; `JSC_useJIT=false` on the same binary gives 13.4 MB; `JSC_jitMemoryReservationSize=16MB` changes nothing (that option sizes the executable pool, which is reserved uncommitted anyway).
   Fix: patch 0004 enables the existing PlayStation reserve-then-commit-on-bump code path on Windows. After it: 18.0 MB private at idle, no region of 128 MB.

So the route that worked is mimalloc plus the 0004 libpas patch; patching `BPlatform.h` for system malloc was not needed and not tried. [INF] Patch 0004 alone would also take 128 MB off the libpas builds; not measured.

### 10.4 ICU: why it cannot be dropped, and the minimal data set

[SRC] JSC cannot be built without ICU at this commit. There is no `ENABLE_INTL` switch and `find_package(ICU ... REQUIRED)` is unconditional. Hard users outside Intl:
- WTF: 27 files include `<unicode/...>`: character properties and case mapping (`uchar.h`, `ustring.h`), grapheme/word/line breaking for string operations (`ubrk.h`, `utext.h`, `TextBreakIterator`), collation (`ucol.h`, `usearch.h`), IDNA for URL parsing (`uidna.h`), normalization (`unorm2.h`), calendars/time zones (`ucal.h`), plus `unum.h`, `udat.h`, `uscript.h`, `ucsdet.h`.
- JSC core: `runtime/JSDateMath.cpp` (time-zone offsets via `ucal`), `runtime/StringPrototype.cpp` (`normalize`, `localeCompare`, locale case mapping), `yarr/YarrCanonicalize.h` (regex case folding), the Temporal ICU bridges.
- JSC Intl: 39 `runtime/Intl*.cpp` files, always compiled.

Static ICU build (`patches\jsc\icu-static\`):
- Source: `icu4c-79.1-sources.tgz`, https://github.com/unicode-org/icu/releases/download/release-79.1/icu4c-79.1-sources.tgz, sha256 `06fa63ecb521048f8082f12ad988f6b678d90cbd88aafce24cbc94902b191d99`, unpacked to `tools\icu-src`.
- `CMakeLists.txt` compiles `source/common/*.cpp` to `icuuc.lib` (5.8 MB) and `source/i18n/*.cpp` to `icuin.lib` (12.8 MB) with clang-cl, `/MD`, `-DU_STATIC_IMPLEMENTATION`.
- Data: the source release ships a prebuilt full `source/data/in/icudt79l.dat` (33.6 MB, 4321 items). `filter-data.py` removes everything not in `keep-items.txt` with the official `icupkg` tool, regenerates the `res_index.res` files with an empty installed-locale list and a `brkitr/root.res` without dictionary references (via `genrb`), and `genccode` turns the result into `icudt.lib` (symbol `icudt79_dat`, linked in, no file at runtime).
- **Result: 53 items, 2,991,344 bytes** (from 33.6 MB).
- This is a post-hoc filter of the official prebuilt archive, not a rebuild of the data from CLDR sources with ICU's data-build filter. [INF] A real filtered rebuild would be smaller still, because the per-tree `pool.res` key pools (about 0.9 MB together) and `coll/root.res` + `ucadata.icu` (0.95 MB) are kept whole here.
- Kept: root locale, time-zone data (`zoneinfo64`, `metaZones`, `timezoneTypes`, `windowsZones`, `zone/tzdbNames`), `supplementalData`, numbering systems, plural rules, root collation, the five root break-rule files, NFKC / NFKC_CF / UTS46 normalization data, emoji and layout properties, and the root + pool bundles of the curr / lang / region / unit / zone trees. Dropped: all 800+ locales, all converters, transliteration, RBNF, break dictionaries, character names, region/language display names, StringPrep profiles.
- Root collation and break rules were kept on purpose: `localeCompare` and string segmentation are plain ECMAScript. Removing them was not tested.

Behaviour with this data (`harness\smoke\jsc\intl-root.js`, log `logs\jsc-x64-jit-slim-intl-root.log`): nothing throws. Every locale resolves to the root/en-US behaviour: `new Intl.NumberFormat("de-DE").format(1234567.5)` gives `1,234,567.5`, `supportedLocalesOf` returns `[]`, Swedish collation order is the root order, `Date.prototype.toString()` shows `GMT+02:00` instead of a zone name, `toLocaleString` dates come out as `2026-12-06 12:00:00 PM`, `RelativeTimeFormat` gives `-1 d`, `DisplayNames` echoes the code. Unchanged: `localeCompare` root ordering, `normalize` (NFC/NFD/NFKC), `toLocaleUpperCase("tr")`, `Intl.Segmenter` grapheme and word, plural rules for `en`, named time zones (`Europe/Berlin` offset correct), regex `\p{Script=...}` and `\p{Emoji}`.

### 10.5 Source changes needed (new patches)

- `0003-boxtube-slim-option-no-debug-info-safeicf.diff` - `BOXTUBE_SLIM` CMake option (default OFF, so the original variants are unaffected).
- `0004-libpas-windows-lazy-commit-compact-heap-reservation.diff` - see 10.3.
- `0005-jsc-fixes-for-builds-without-ftl-or-dfg.diff` - three upstream build breaks in configurations upstream evidently does not build:
  - FTL/WebAssembly off: `bytecode\InlineCacheCompiler.h(289,12): error: incomplete type 'JSC::CCallHelpers' named in nested name specifier` - add `#include "CCallHelpers.h"`.
  - DFG off: `wtf\TrailingArray.h: error: invalid application of 'alignof' to an incomplete type 'JSC::SimpleJumpTable'` (and `StringJumpTable`) - add `#include "JumpTable.h"` to `jit/BaselineJITCode.h`.
  - DFG off: `jit\JITInlineCacheGenerator.h(86,22): error: member access into incomplete type 'JSC::DFG::UnlinkedPropertyInlineCache'` plus a `Variant.h` visitor static assertion - make `CompileTimePropertyInlineCache` omit the DFG alternative when `!ENABLE(DFG_JIT)`.
  That only three small fixes were needed says Baseline-only is close to buildable upstream, but it is clearly an untested configuration; only the smoke and API tests above were run on it.
- A trap hit on the way: a first configure with a wrong `ICU_ROOT` silently picked up the Windows SDK's `icuin.lib` / `icuuc.lib` (`Windows Kits\10\Lib\...\um\x64`) and cached them, giving `lld-link: error: undefined symbol: ubrk_next_79` etc. at link time. Check `ICU_*_LIBRARY_RELEASE` in `CMakeCache.txt` if that appears.

### 10.6 What a host must link (and what to change in `scripts\harness-jsc.cmd`)

Variant directory is `build\jsc\x64-<variant>` with `<variant>` = `jit-mi`, `jit-slim`, `jit-baseline`, so `JSC_VARIANT` works unchanged. Includes and `-DSTATICALLY_LINKED_WITH_JavaScriptCore -DWIN32` are as before.

| | `jit-mi` | `jit-slim`, `jit-baseline` |
|---|---|---|
| JSC libs | `lib\JavaScriptCore.lib lib\WTF.lib lib\bmalloc.lib` | same |
| Extra object | `%B%\Source\bmalloc\mimalloc\mimalloc\CMakeFiles\mimalloc-obj.dir\src\static.c.obj` | same |
| ICU libs | `tools\icu\x64\lib64\{icudt,icuin,icuuc}.lib` (import libs) | `tools\icu-static\x64\lib\{icuin,icuuc,icudt}.lib` (static) |
| ICU DLLs in the bin dir | yes (the build script copies them) | none |
| compiler-rt | `clang_rt.builtins-x86_64.lib` | same |
| System libs | existing list + `bcrypt.lib` | existing list + `bcrypt.lib` |
| Linker options | `/OPT:REF` | `/OPT:REF /OPT:SAFEICF` (optional, size only) |
| Extra define | none | `-DU_STATIC_IMPLEMENTATION` only if the adapter itself includes ICU headers; a pure C-API adapter needs nothing |

Concretely in `harness-jsc.cmd`, for x64: today `JSCEXTRA` is only the builtins lib and `ICULIB` is fixed to `tools\icu\x64\lib64`. For these three variants set `JSCEXTRA` to the builtins lib **plus** the mimalloc `static.c.obj` and `bcrypt.lib` (x64 needs both, unlike x86 which has only the object); for `jit-slim` / `jit-baseline` additionally set `ICULIB=%ROOT%\tools\icu-static\x64\lib` and skip any step that expects ICU DLLs next to the exe. `harness\smoke\jsc\build-apitest.cmd` does exactly this and can be used as the reference.
