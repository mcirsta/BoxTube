# Embedded JS engine comparison — Windows phase (i686 and x86-64)

Date: 2026-12-07. Scope of this phase: prove every candidate on native Windows (32-bit where it builds), web client first, TV client second. **ARM32, QEMU user mode and the 256 MiB system-mode guest are not done yet**; everything about ARM below is an estimate or source inspection and is labelled so.

Evidence labels: **[M]** measured here with the common harness · **[L]** verified against live Google servers · **[B]** successful build · **[S]** source inspection · **[E]** estimate/inference · *not measured* where nothing was run.

## 1. Candidates and exact revisions

| engine | revision | Windows builds [B] | local patches |
| --- | --- | --- | --- |
| QuickJS-NG | `d7215b0a` (tag v0.18.0) | x86, x64 (clang-cl and MSVC) | none |
| Escargot | `796179c0` (v5.1.2-78) | x86, x64, x86-icu, x86-munmap, x86-nothread | `patches/escargot/0001` (`_tzname`), `0002` (MSVC catch); munmap variant is a build flag |
| JavaScriptCore (JSCOnly) | `5b429432` | x64 JIT, x64 interpreter-only (asm LLInt), x64 C-loop, **x86 C-loop (i686, mimalloc)** | `patches/jsc/0001`, `0002` (apply once after cloning) |

Per-engine build notes, failure logs and causes: `report/notes-quickjs-ng.md`, `notes-escargot.md`, `notes-jsc.md`, `notes-acceptance.md`, `logs/`. Build scripts: `scripts/build-<engine>-win.cmd`, harness: `scripts/build-harness-win.cmd`.

A fourth candidate was evaluated and dropped on 2026-12-08: it never obtained an integrity token (its direct `eval` cannot see the enclosing function's locals, which BotGuard relies on), had the highest memory of the small engines and crashed on out-of-memory. Its adapter, build scripts, notes and logs were removed from the tree; they remain in git history up to commit `9647110`, and its raw rows remain in `results/2026-12-07/`.

## 2. Workload and harness

- Common native harness `harness/native` (one `Engine` interface, one adapter per engine, string-only boundary, six host functions). The same JS (`harness/js`: shim, data-driven DOM, driver, bundled yt-dlp EJS solver) runs unchanged on every engine and in a bare Node `vm` context as reference.
- Fixtures: `fixtures/manifest.json` (two player versions × five variants, BotGuard interpreter and challenge, sha256).
- Each scenario runs in a fresh process: `node scripts/run-matrix.mjs <tag...>` → `results/<date>/<tag>.jsonl`; `node scripts/summarise.mjs` → `summary.md` / `summary.json`. Live checks: `scripts/bg-reliability.mjs`, `harness/ref/accept.mjs`.
- Memory is process private bytes unless stated; desktop CPU timings are only useful relative to each other.

## 3. Results (all [M], i686 unless marked; full tables in `results/2026-12-07/summary.md`)

### Correctness
All four engines produce the expected `n` and signature for player `3661b2b3` (matches the EJS test vectors) and byte-identical preprocessed output.

### Size (harness exe with engine statically linked)

| | QuickJS-NG x86 | Escargot x86 | JSC x64 interp. | JSC x64 JIT |
| --- | --- | --- | --- | --- |
| exe | 1.0 MB | 2.8 MB | 16.5 MB + 38 MB ICU DLLs | 31.3 MB + 38 MB ICU DLLs |

### Player workload

| | QuickJS-NG x86 | Escargot x86 (munmap) | JSC x64 interp. | JSC x64 JIT |
| --- | --- | --- | --- | --- |
| engine init | 1 ms / 1.1 MB | 2 ms / 3.9 MB | 38 ms / 275 MB commit (≈13 MB resident) | 15 ms / 275 MB commit |
| cold preprocess (3.1 MB player) | 7.9 s | 6.2 s | 4.6 s | 0.9 s |
| cold peak | 125 MB | 121 MB | 192 MB WS | 334 MB WS |
| after destroy | 4.3 MB | 9.0 MB (169 MB without munmap) | 392 MB commit | 525 MB commit |
| cached preprocessed load | 566 ms, peak 68 MB, 30 MB loaded | 1.28 s, peak 46 MB, 24 MB loaded | 208 ms, 52 MB WS | 195 ms, 111 MB WS |
| bytecode cache | 16 MB blob, load 209 ms, peak 59 MB, 20 MB loaded | unsupported on Windows (POSIX only [S]) | not wired up | not wired up |
| `n` solve warm / 100× | 4 ms / 226 ms | 1 ms / 103 ms | 5 ms / 45–187 ms | 37–175 ms |

Cold preprocessing (parse + AST rewrite of the whole player) exceeds 64 MB on **every** engine; a 48 MB engine heap limit fails on both small engines that have one. The preprocessed output is engine-independent, so it can be produced once and cached (or produced off-device).

### BotGuard

| | QuickJS-NG | Escargot | JSC |
| --- | --- | --- | --- |
| interpreter loads, challenge runs, snapshot | ok | ok | ok |
| integrity token issued by server [L] | yes | yes | yes |
| peak private | 5.0 MB | 10.0 MB | ≈28–44 MB WS |
| 12 fresh live runs [L] | 11/12 | 12/12 | JIT 11/12, interp. 10/12 |

- The ~1-in-12 rejection occurs on several engines, so it is attributed to the DOM stub's handling of BotGuard's random property sampling [E]; one retry with a fresh challenge covers it.

### JavaScriptCore on i686 (C-loop interpreter, the only 32-bit mode current WebKit has) [M]

| | JSC x86 C-loop | QuickJS-NG x86 (for comparison) |
| --- | --- | --- |
| exe | 15.9 MB + 39 MB ICU DLLs | 1.0 MB |
| init | 9 ms, 8.0 MB private | 1 ms, 1.1 MB |
| cold preprocess / peak private | 5.25 s / 335 MB (330 MB still held after destroy) | 7.9 s / 125 MB (4.3 MB) |
| cached preprocessed load | 199 ms, peak 60 MB, 60 MB loaded | 566 ms, peak 68 MB, 30 MB loaded |
| 100× `n` | 66 ms | 226 ms |
| BotGuard live | issued, peak 30.6 MB | issued, peak 5.0 MB |
| 20 cycles, private after 1 → 20 | 63.6 → 65.9 MB | 3.7 → 5.7 MB |
| overlap peak | 86.2 MB | 73.9 MB |
| runaway loop | interrupted, reusable | interrupted, reusable |
| heap limit / OOM | none; small-object exhaustion aborts the process | limit works, recoverable |

The 275 MB commit seen on x64 is a libpas-on-Windows artefact [E from S]; the i686 build uses mimalloc and idles at 8 MB. Even so, 32-bit JSC is 2–3× faster than QuickJS-NG but holds 2–3× the memory, does not give memory back after the cold step, and has no heap limit.

Current WebKit has **no 32-bit JIT and no 32-bit asm interpreter** [S]: the ARMv7 JIT was removed in `857bd433` (2026-08-01) and 32-bit JSValues in `29ceb3c0` (2026-08-02). Any ARMv7 JIT work means forking the parent of `857bd433`; that revision was not built.

### Lifecycle and resource control

| | QuickJS-NG | Escargot (munmap) | JSC |
| --- | --- | --- | --- |
| 20× create/work/destroy, private after 1 → 20 | 3.7 → 5.7 MB | 13.5 → 14.4 MB | 271 → 270 MB commit (interp.) |
| persistent BotGuard + 5 temporary player runtimes, peak | 73.9 MB | 49.1 MB | 65.5 MB WS (interp.) |
| runaway loop | interrupted, runtime reusable | **not interruptible** (no API; process killed) | interrupted, reusable (time limit must be re-armed in its callback) |
| out of memory at 32 MB | clean exception, runtime reusable | reported, VM must be discarded | **no heap limit**; unbounded run reached 26.5 GB |
| cached load under 32 MB heap limit | fails (needs the bytecode path or a higher limit) | ok | n/a |

## 4. Live YouTube flow (logged out, no cookies/account) [L]

Details and commands: `report/notes-acceptance.md`, records in `results/2026-12-07/acceptance-engines.jsonl` and `results/acceptance.jsonl`.

| stage | status |
| --- | --- |
| Player JS fetched, signature timestamp, sig + `n` solved by engine | verified on QuickJS-NG, Escargot, JSC (both), Node reference |
| Media served with solved values (TV client, itag 18, 6 MiB, HTTP 206) | verified; untransformed `n` → 403, untransformed signature → 403 |
| TV client (TVHTML5 7.x) logged out | works once the 8-digit signature timestamp of the `tcl` player build and the page's full context are sent; no DRM seen in ~10 sessions |
| BotGuard challenge → interpreter → snapshot → integrity token → mint | verified on QuickJS-NG, Escargot, JSC |
| PO token accepted and rejected by a Google endpoint | **subtitles only**: video-bound token → captions returned; none/corrupt/random/wrong-binding → empty |
| PO token accepted by the media servers (SABR, enforced video) | **verified 2026-12-08** on QuickJS-NG (i686, x64, unpatched), Escargot (i686, x64), JavaScriptCore (i686 C-loop, x64 JIT) and the Node reference: `StreamProtectionStatus` OK with our token; pending → required with none, a random or a corrupted one. See `notes-acceptance.md` §9 Since 2026-12-10 the WEB integrity token grades 60 bytes, as in real Chrome (43 of 44 fresh challenges, the same on all engines; shim data from Chrome 159), and no challenge is left without a token; see `notes-acceptance.md` §12. |
| PO token accepted by the TV media servers (TVHTML5 SABR, same video) | **verified 2026-12-08** on the same six engine builds and Node: token bound to the session's visitor data, minted with the plain `jnn` recipe → OK on 7/7 requests; video-bound, corrupted, random or none → pending. Enforcement is softer than WEB (pending never became required within ~1 min). `notes-acceptance.md` §10 |
| `pot` on plain HTTPS format URLs | not enforced on any URL we could obtain (any token or none → 206) |

"Integrity token issued" is not proof of an accepted PO token: the first recipe (`jnn Create/GenerateIT`) produced tokens the media servers ignored. The current web app uses a page-embedded challenge and Innertube `att/log`, and the server grades the snapshot; the grade is readable as the integrity token's length (60 bytes clean Chrome, 64 the most the media servers honoured, our engines get 64). Getting there needed DOM-stub fidelity work and, for non-V8 engines, the time-zone name in `Date.prototype.toString()`. The margin is thin: two unidentified checks still fail and a third means refusal. About one page challenge in five grades worse on every engine and needs a fresh challenge (`notes-acceptance.md` §9.3).

Independently, playback is achievable without a PO token through clients that hand out ordinary signed URLs (`tv_downgraded`, `tv_samsung`, `tv_simply`: all 27 formats; `tv`/`mweb`: itag 18), which need only sig + `n`.

## 5. Recommendation (Windows evidence only)

1. **QuickJS-NG is the best demonstrated fit.** Smallest binary and idle memory, returns memory fully, has a real heap limit, interrupt and bytecode cache, recovers from OOM, passes every workload, and is plain C with no JIT or platform-specific GC — the lowest ARM32/iOS porting risk [E]. Steady state with bytecode cache: ~20 MB for the player runtime plus ~5 MB for BotGuard.
2. **Escargot is the credible second**: lowest memory on the cached-source path and fastest warm solves, but only with the munmap GC build, and it has no interrupt and no recoverable OOM, so it needs process-level isolation or an engine patch.
3. **JavaScriptCore** is 5–9× faster cold but far too heavy for a 64 MB budget on this evidence (52–111 MB resident for the cached player alone, no heap limit, 16–31 MB binary plus ICU). It is the natural second backend on ARM64/x86-64 platforms that ship it as a system framework; building and carrying it ourselves is not justified by these results.
4. Independently of the engine: **never preprocess the player cold on the device** if avoidable. Cache the preprocessed source (and bytecode on QuickJS-NG), or accept a one-off ~110–125 MB peak in a short-lived runtime.

## 6. Direct answers

- **Which implementation is currently demonstrated to work best?** QuickJS-NG v0.18.0 [M, L], with Escargot (munmap build) second.
- **Strongest historical fork candidate?** Identified but not built: the parent of WebKit `857bd433` is the last revision with the ARMv7 JIT [S]. For the other engines the current revisions work and no fork is needed.
- **Does the ARMv7 JIT justify its work?** Not measured. On x64 the JIT cuts cold preprocessing from 4.6 s to 0.9 s but doubles memory; since the cold step can be cached away and warm solves take milliseconds on interpreters, the Windows evidence points to "no" [E].
- **Memory peaks inside the constrained guest?** Not measured (no guest yet). Windows i686 process peaks: cold 109–125 MB (QuickJS-NG), cached 59–68 MB, BotGuard 5 MB.
- **Which parts of the real flow were verified?** Player fetch, sig and `n` accepted by media servers (and rejected when wrong), TV and mobile-web clients logged out, BotGuard through integrity token and minting, PO token accepted/rejected on subtitles, and (2026-12-08) PO token accepted by the media servers on an enforced video for QuickJS-NG, Escargot and JavaScriptCore, for both WEB (page-challenge flow, video-bound) and TVHTML5 (plain recipe, visitor-bound).
- **What still needs testing on the Apple TV?** Everything hardware-specific: ARM32 builds, real timings (expect the 6–8 s cold step to be far slower [E]), memory under the OS's actual limits, TLS/network stack, and decode of the formats the usable clients return.
- **Next experiment with the largest payoff?** The PO-token gap is closed on Windows (§4). Next: the ARM32 QEMU user-mode run of QuickJS-NG and Escargot to replace the memory/time estimates with measurements.

## 7. Open items
- Player cost: a token-scan slicer (no syntax tree) cuts the player to a 28-175 KB file that loads in 3-17 ms at under 6 MB peak on QuickJS-NG i686, same answers as the full solver on all ten fixture players; see `report/notes-player-slicing.md`. Native C++ port in the harness (`player-slim`): first sight of a player 0.44-0.56 s at 42-48 MB peak (was 8-12 s, 125-146 MB), later starts 10-24 ms at 2-4 MB (was 0.45-0.57 s, 59-73 MB); output byte-identical to the prototype. ARM32 not measured. With this flow all engines start in 10-23 ms; QuickJS-NG is the pick on i686 (8 MB) and ties JavaScriptCore JIT on x86-64 session time (table in the notes), so the earlier speed argument for JavaScriptCore on x86-64 now rests only on first-run time (0.34 s vs 0.51 s) and many-solve workloads.

- PO token: the two failed checks on WEB were identified on 2026-12-10 (interface lists of the iframe window, judged against the Chrome version in the User-Agent) and fixed in the shim; grades are now 60–63 bytes against a refusal threshold of 66, identical on all engines, for +8 ms boot and +1.9 MB peak on QuickJS-NG i686 (notes-acceptance.md §11). The interface data and the User-Agent must be refreshed together when moving to a newer Chrome; on TV the `att/get`/`att/log` flow was not needed and not tried, and tolerance of "pending" beyond a minute is unmeasured; summer-time zone names untested on QuickJS-NG (its Windows build reports the same UTC offset in January and July).
- JSC: bytecode cache is not reachable from the C API (needs a C++ host using internals) [S]; x64 C-loop not run through the harness; ICU data trimming not attempted.
- Escargot heap-used statistic wraps in the munmap build (reports ~4000 MB); harness reporting issue, not engine memory.
- Linux/ARM32 QEMU user mode, 256 MiB system-mode guest, historical JSC ARMv7 JIT.

## 8. JavaScriptCore revisited: slim x64 JIT build (added after the first report)

Question: is JSC with a JIT worth keeping as a candidate (an ARMv7 JIT would need a fork of the parent of `857bd433`), once the ICU DLLs and the Windows allocator artefact are removed? All [M] on x64, raw data `results/2026-12-07/jsc-jit-{mi,slim}-x64.jsonl`, `jsc-tiers-*.jsonl`; build details in `report/notes-jsc.md`.

Variants: `x64-jit-mi` = mimalloc instead of libpas; `x64-jit-slim` = mimalloc, ICU linked statically with minimal embedded data (3.0 MB data library, no DLLs), no FTL / WebAssembly / sampling profiler.

| | x64-jit (original) | x64-jit-slim |
| --- | --- | --- |
| harness exe | 31.2 MB + 38 MB ICU DLLs | 29.2 MB, no DLLs |
| private bytes after init | 275 MB | 17.9 MB |
| resident after init | 12.7 MB | 12.5 MB |
| cold preprocess | 0.7–1.5 s | 0.8–0.9 s |
| cold peak resident | 334 MB | 316 MB |
| cached player loaded (resident / private) | 111 / 327 MB | 96 / 221 MB |
| BotGuard live peak (resident / private) | 44 / 277 MB | 43 / 100 MB |
| live BotGuard integrity token | issued | issued |

Tier and option sweep on the slim build (resident MB; `scripts/jsc-tiers.mjs`):

| configuration | cold preprocess | cold peak | cached loaded | 100× n | BotGuard peak |
| --- | --- | --- | --- | --- | --- |
| DFG + Baseline (build default) | 0.88 s | 314 | 93 | 42 ms | 39 |
| Baseline only | 1.61 s | 296 | 88 | 38 ms | 29 |
| JIT only for hot code + small-heap GC tuning | 1.67 s | 246 | 69 | 45 ms | 28 |
| interpreter | 4.56 s | 235 | 66 | 60 ms | 26 |
| interpreter + small-heap GC tuning | 5.61 s | 206 | 65 | 77 ms | 20 |

Findings:
- ICU can not be removed but stops being a deployment problem: static, 3 MB of data.
- The 275 MB start-up commit is gone. Under load, private bytes still run about 2× resident (JIT pool and allocator arenas are committed ahead of use on Windows); not expected on mmap platforms [E].
- mimalloc keeps freed memory by default (314 MB resident after engine destroy). With `MIMALLOC_PURGE_DELAY=0` it drops to 51 MB resident after destroy [M]; a short-lived helper process removes the issue completely.
- The slimming does not reduce working memory: the loaded player is still 65–95 MB resident against 20–30 MB on QuickJS-NG and 24 MB on Escargot, and the cold peak stays above 200 MB in every configuration.
- The JIT's benefit on this workload is the cold step (≈1 s against 4.5 s interpreted, 6–8 s on QuickJS-NG/Escargot). Warm solves are milliseconds on every engine.
- Still no heap limit and no C-API bytecode cache.

Conclusion for the decision: JSC with a JIT is viable where 250–320 MB peak in a helper process and ~70–95 MB steady state are affordable (x86-64/ARM64 devices with ≥1 GB). On a 256 MB device its cold peak does not fit in any measured configuration, JIT or not, so the ARMv7-JIT fork would buy speed on a step that should be cached anyway. [M for the x64 numbers; E for the transfer to ARMv7.]

### Baseline-JIT-only build (`x64-jit-baseline`: interpreter + Baseline JIT, the tier set an ARMv7 fork would most plausibly keep) [M]

| | x64-jit-slim (Baseline + DFG) | x64-jit-baseline |
| --- | --- | --- |
| `jsc.exe` / harness exe | 30.9 / 29.2 MB | 26.5 / 25.0 MB (20.3 MB of `jsc.exe` is engine, ~5.9 MB static ICU) |
| cold preprocess | 0.93 s | 1.50 s |
| cold peak resident | 316 MB | 299 MB |
| cached player loaded, resident | 96 MB | 86 MB |
| 100× n | 45 ms | 36 ms |
| BotGuard live | issued, 43 MB peak resident | issued, 34 MB peak resident |
| overlap peak resident | 137 MB | 160 MB |

Dropping DFG saves about 4.5 MB of binary and ~10 MB resident and costs ~0.6 s on the cold step; it does not change the conclusion. Build notes: three small upstream build fixes were needed for the no-FTL / no-DFG configurations (`patches/jsc/0005`); the start-up commit needed mimalloc plus a libpas patch (`0004`); root-only ICU data means every locale formats as root/en-US (one Intl smoke check fails by design). See `report/notes-jsc.md` §10.

## 9. Decision (2026-12-08)

**Engine: QuickJS-NG, on every target, together with our own token-scan player slicer** (`harness/native/slicer.h`, `report/notes-player-slicing.md`). Reasons: smallest binary (about 1 MB), lowest memory (8 MB working set on later starts), fastest later start on both i686 and x86-64, real heap limit and interrupt, plain C. JavaScriptCore stays an option only where the platform ships it.

History check (`harness/slicer/history-check.mjs`, `results/2026-12-08/player-slim-history.jsonl`): on the eight player versions of 2026-11-20 to 2026-12-03, against the reference solver's published answers, the slicer solves 52 of 52 files. It first solved 41: five small changes to entry detection and one bug in the slim cut were needed, all within two weeks of players, so entry detection must be expected to follow the reference solver's rules as they change (`report/notes-player-slicing.md`, "Older player versions"). A slim file that hits a cut function is rejected and rebuilt automatically.

Player build (live, 2026-12-08, `results/2026-12-08/variant-accept.jsonl`): the media servers accept answers from the plain `main` / `tv` player builds, with that build's signature timestamp, for WEB, `tv_samsung` and `tv_simply`, even when the page named a `tcl` build. Only the Cobalt-agent TV clients (`tv`, `tv_downgraded`) demand the 8-digit `tcl` timestamp. In the history set all 39 plain-build files use the simple direct entry form and all 13 `tcl` files the keyed forms, so the client should solve with `main` / `tv` and keep the keyed rules as fallback (`report/notes-player-slicing.md`, "Which player build to solve with").

Entry detection, second layer (2026-12-08): besides the strict rules the slicer now lists every top-level function that mentions `alr` / `yes` (literally or through the name table) with the plausible ways to call it, and the engine checks each candidate's behaviour before anything is recorded: `get("alr")` is `"yes"`, `n` changes and is stable, the signature comes back as a fixed rearrangement. With the strict rules switched off this alone finds the same entry on all 62 player files (52 of 52 history files match the reference solver's answers), rejected 475 wrong candidates and accepted none, and survives rewritten entry statements (14 of 14). Normal-path cost: 14 ms median on the first run, nothing on later starts (`report/notes-player-slicing.md`, "Entry detection, second layer").

Player cache with last-good fallback (2026-12-08, harness scenario `player-cache`): the cache keeps a slim file per player version and a list of good and bad versions; a version that cannot be built is listed bad and the newest good one answers, with its own signature timestamp. Offline 11 of 11 steps on five engine builds; live, WEB and `tv_samsung` requests were accepted while answering from an 18-day-old player after the current one was made unusable. Found on the way: a correctly solved format URL is refused (403) when used less than about 3 s after the player response (0 of 7 accepted under 2.5 s, 12 of 12 from 4 s) and accepted on retry, so the client must wait about 4 s or retry before blaming the player version (`report/notes-player-slicing.md`, "Player cache with last-good fallback").
