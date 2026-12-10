# Player slicing: running only the part of the player the solver needs

Evidence labels: [M] measured here, [L] live YouTube, [I] inferred, [N] not measured.
Date: 2026-12-08. Players: `fixtures/2026-12-06/` (two versions, 05692067 and 3661b2b3, five variants each:
`main`, `tcl`, `es6`, `tv`, `tv_es6`). Raw rows: `results/2026-12-08/player-slices.jsonl`.

## Why

The signature / `n` solver needs a few dozen functions out of a 2.4-3.4 MB player. Until now the options were:

| path (QuickJS-NG, i686) | time | peak private memory |
|---|---|---|
| cold: AST preprocess of the player inside the engine | 7.9 s | 125 MB |
| cached preprocessed player (still the whole player) | 0.45-0.57 s | 59-73 MB |

Neither is comfortable on a 256 MB ARM device that is several times slower than this PC. The preprocessing step is
the expensive one because it builds a syntax tree of the whole player in JavaScript.

## What was built (`harness/slicer/`)

No syntax tree anywhere. One linear token scan (identifiers, numbers, strings, templates, regex literals,
punctuation) splits the player's wrapper function into its top-level statements. Three things are built on that:

1. **Entry detection** (`entry.mjs`). Finds the function the solver calls with the same rules as the AST solver,
   applied to token sequences (so line breaks inside the code do not matter). For each top-level function in file
   order: the statement `x.set("alr","yes");` in its body (`main`, `es6`, `tv`, `tv_es6`); or, for the `*tcl`
   variants, a name table (`'..}..'.split("}")` or an array of more than 500 strings), `new X(a,!0)` in the body
   and a call `x[T[v^P]](T[v^A],T[v^B])` whose indices spell set/alr/yes under one key. The key reaches the
   function in one of three ways, each seen in real players: a call site `NAME(a,b,..)` or `(0,NAME)(a,b,..)`
   with `a^b`, `a+b` or `a-b` equal to the key; a call site `NAME(key,..)`; or a global read at the top of the
   function (`var v=G[37]%51070`), which is then set before the call. The solver's preamble and tail are fixed
   text (`solver-template.json`, 978 + 1781 bytes); only the entry call and that optional assignment differ.
2. **Lazy player** (`lazy.mjs`). Every top-level `X=function(..){..}` / `function X(..){..}` of 80 bytes or more is
   replaced by a stub `X=__M(i)`; the body is compiled with a direct `eval` inside the wrapper on first call.
   Nothing is removed, so nothing can be missing. Running one `n` and one signature challenge records which bodies
   actually ran.
3. **Slim player** (`slice.mjs`, `lazy: {only}`). A name-based reachability walk from the entry over the top-level
   statements, in which a function body counts as code only if it ran in step 2. Bodies that did not run become
   dead stubs that throw a clear error, and everything only they referenced is dropped.

Static slicing alone (step 3 without step 2) does not work on current players: `tcl` routes most code through
shared dispatcher functions selected by numeric opcodes, so name-based reachability keeps 85% of it (23% on `main`).
Recording what ran is what cuts through that.

## Correctness [M]

`node harness/slicer/lazy-check.mjs`: for each player, answers of the lazy, trimmed and slim files are compared
with the full AST solver on 25 `n` and 13 signature challenges (1 + 1 of them are the warm-up used for recording).
Preamble, tail and entry call come from `entry.mjs`; the AST solver is used only as the reference.

| player | function bodies | bodies that ran | bytes that ran | slim file bytes | lazy = full | slim = full |
|---|---|---|---|---|---|---|
| 05692067-main | 6604 | 88 | 31,545 | 36,842 | yes | yes |
| 05692067-tcl | 6653 | 123 | 64,682 | 174,588 | yes | yes |
| 05692067-es6 | 3214 | 68 | 25,791 | 34,897 | yes | yes |
| 05692067-tv | 5239 | 57 | 10,835 | 32,599 | yes | yes |
| 05692067-tv_es6 | 2837 | 40 | 7,838 | 27,649 | yes | yes |
| 3661b2b3-main | 6610 | 93 | 33,028 | 38,679 | yes | yes |
| 3661b2b3-tcl | 6640 | 123 | 61,666 | 150,597 | yes | yes |
| 3661b2b3-es6 | 3211 | 67 | 26,398 | 34,929 | yes | yes |
| 3661b2b3-tv | 5249 | 57 | 10,836 | 35,462 | yes | yes |
| 3661b2b3-tv_es6 | 2831 | 40 | 7,839 | 182,248 | yes | yes |

Entry detection agrees with the AST solver on all ten (`node harness/slicer/make-template.mjs`). No function outside
the recorded set was called by any of the 36 further challenges ("ran" stays the same after all of them).

## Cost in the engines [M]

`node harness/slicer/measure.mjs --exe build/harness/bt-<engine>.exe` (scenario `player-cached`: fresh process, load
the file, solve). Peak private memory is for the whole process (an empty QuickJS-NG harness process is about 3 MB).

QuickJS-NG, i686, player 05692067 (the other version is within a few percent, see the jsonl):

| variant | file | load ms | first `n` ms | warm `n` ms | peak private MB |
|---|---|---|---|---|---|
| main | full preprocessed | 510 | 3.6 | 3.6 | 68.3 |
| main | lazy | 223 | 8.4 | 3.2 | 26.7 |
| main | slim | **3.4** | 4.8 | 2.3 | **3.7** |
| tcl | full preprocessed | 566 | 4.2 | 4.1 | 72.9 |
| tcl | lazy | 225 | 20.2 | 3.8 | 27.5 |
| tcl | slim | **16.7** | 11.4 | 2.9 | **5.3** |
| es6 | full preprocessed | 483 | 3.6 | 3.6 | 65.3 |
| es6 | lazy | 332 | 8.8 | 3.5 | 32.7 |
| es6 | slim | **3.3** | 4.7 | 2.3 | **3.7** |
| tv | full preprocessed | 454 | 3.5 | 3.5 | 61.1 |
| tv | lazy | 229 | 4.7 | 3.1 | 25.7 |
| tv | slim | **5.0** | 2.5 | 2.2 | **3.6** |
| tv_es6 | full preprocessed | 463 | 3.5 | 3.5 | 59.1 |
| tv_es6 | lazy | 318 | 4.8 | 3.3 | 30.8 |
| tv_es6 | slim | **4.1** | 2.5 | 2.1 | **3.6** |

Other 32-bit engines, player 05692067 (`main` / `tcl` / `tv`), slim file versus full preprocessed file:

| engine | load ms full | load ms slim | peak MB full | peak MB slim | answers |
|---|---|---|---|---|---|
| Escargot | 1290 / 1330 / 1010 | 9.2 / 21.7 / 6.3 | 51 / 48 / 37 | 6.5 / 7.8 / 5.9 | same |
| JavaScriptCore (C-loop) | 208 / 221 / 174 | 4.2 / 16.4 / 4.4 | 57 / 62 / 50 | 27 / 35 / 22 | same |

## Native port: the whole flow on the device side [M]

`harness/native/slicer.h` is a C++ port of the scan, the entry detection and both emitters (about 500 lines, adds
127 KB to the i686 harness exe). Harness scenario `player-slim <player.js>` runs what a device would run the first
time it sees a player version; `player-slim-cached <prefix>` is every later start. No solver bundle and no syntax
tree are loaded in either.

1. read the player, native token scan (entry call, statements, function bodies),
2. emit the lazy file, boot the engine, load it, solve one `n` and one signature, read back which bodies ran,
3. emit the slim file and store it,
4. (later starts) boot, load the slim file, solve.

`node harness/slicer/native-check.mjs` (QuickJS-NG, i686; raw rows in `results/2026-12-08/player-slim-native.jsonl`).
"vs prototype" compares the files the native code wrote with the JavaScript prototype's, byte for byte.
"first run total" is steps 1-3 including file reads and engine boot; peaks are private bytes of the whole process.

| player | entry | scan ms | lazy emit ms | lazy load ms | record ms | slim emit ms | first run total ms | first run peak MB | lazy file vs prototype | slim file vs prototype | cached: boot+load ms | cached: first n ms | cached: peak MB | ok |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 05692067-es6 | jw( (direct) | 72.0 | 14.6 | 360.6 | 9.9 | 72.4 | 578.1 | 48.2 | identical | identical | 11.1 | 4.8 | 2.1 | yes |
| 05692067-main | aQ( (direct) | 101.2 | 24.7 | 248.3 | 10.5 | 82.6 | 510.0 | 44.3 | identical | identical | 10.0 | 5.5 | 2.2 | yes |
| 05692067-tcl | tj(57 | 121.1 | 25.8 | 259.8 | 23.9 | 87.2 | 562.0 | 48.3 | identical | identical | 24.0 | 11.6 | 4.1 | yes |
| 05692067-tv | QQ( (direct) | 79.6 | 21.4 | 254.7 | 4.9 | 68.3 | 469.1 | 42.1 | identical | identical | 11.8 | 2.5 | 2.0 | yes |
| 05692067-tv_es6 | AV( (direct) | 68.7 | 17.1 | 347.6 | 5.1 | 62.7 | 547.1 | 44.9 | identical | identical | 10.9 | 2.5 | 2.0 | yes |
| 3661b2b3-es6 | Vl( (direct) | 72.9 | 14.6 | 357.5 | 12.4 | 72.0 | 577.6 | 48.5 | identical | identical | 12.0 | 5.6 | 3.0 | yes |
| 3661b2b3-main | iQ( (direct) | 105.0 | 25.3 | 248.8 | 12.2 | 83.3 | 516.5 | 44.7 | identical | identical | 10.2 | 5.9 | 3.1 | yes |
| 3661b2b3-tcl | Qb(61 | 119.6 | 26.3 | 258.9 | 20.3 | 88.5 | 558.2 | 48.0 | identical | identical | 19.7 | 11.9 | 3.5 | yes |
| 3661b2b3-tv | PQ( (direct) | 79.9 | 20.0 | 262.8 | 5.9 | 69.3 | 478.7 | 42.3 | identical | identical | 13.4 | 3.5 | 2.9 | yes |
| 3661b2b3-tv_es6 | yV( (direct) | 68.0 | 16.2 | 347.2 | 7.1 | 65.1 | 545.0 | 45.3 | identical | identical | 42.1 | 3.7 | 5.1 | yes |

For comparison, the path used until now, same machine, same engine, `tcl` player: AST preprocess 12.4 s (7.9 s on
`main` in an earlier, quieter run) with a 146 MB peak, then 0.45-0.57 s and 59-73 MB on every later start.

Where the first-run time goes: about half is the engine parsing the lazy file's skeleton (stubs plus the statements
that are not functions; more on `es6` players because classes stay eager), a third is the two native passes.
Where the first-run memory goes: about 20 MB is the token array and analysis held by the scanner while the engine
(about 25 MB) loads the lazy file. Dropping the scanner before the engine starts and scanning again afterwards
would trade roughly 80 ms for roughly 15 MB; not done.

Safety net [M]: a function that was cut throws `lazy player: a function that was trimmed away got called` and also
sets a counter that `yt_solve` checks after every solve, so an answer is discarded even if player code caught the
error. `player-slim-cached <prefix> <player.js>` then rejects the slim file and runs the first-run flow again with
the failing challenge added to the recording. Tested by writing slim files with the last 1, 3, 20 and 200 recorded
bodies left out (`player-slim ... --drop <n>`): each was rejected on the first solve (or at load) and rebuilt, and
the answers after the rebuild were the reference ones.

## All engines with the slim flow [M]

`node harness/slicer/native-check.mjs --exe build/harness/bt-<engine>.exe` on all ten fixture players per engine build
(harnesses rebuilt with `scripts/build-all-harness-win.cmd`; rows in `results/2026-12-08/player-slim-engines.jsonl`).
Medians are over the ten players, maxima are the worst player (the one with the largest slim file). "Later start"
includes creating the engine and loading the shim (no solver bundle). Working set is used for memory because
JavaScriptCore commits a few hundred MB of address space it never touches, which makes private bytes misleading
for it; both are shown for later starts. BotGuard is the existing offline fixture run (`bg fixtures/2026-12-06`),
whole process, of which about 100 ms is timer waits the challenge imposes on every engine.

i686:

| engine | first run ms, median (max) | first run peak working set MB | later start: boot + slim load ms, median (max) | first `n` ms | warm `n` ms each | later start peak working set MB | later start peak private MB | BotGuard offline run ms | players ok, files identical |
|---|---|---|---|---|---|---|---|---|---|
| QuickJS-NG | 547 (578) | 52.3 | 11.8 (42.1) | 5.5 | 2.37 | 9.3 | 5.1 | 193 | 10/10, 10/10 |
| Escargot | 720 (973) | 57 | 14.3 (39.4) | 7.4 | 1.41 | 11.9 | 6.5 | - | 10/10, 10/10 |
| Escargot (munmap) | 734 (986) | 51.4 | 13.9 (40.8) | 7.4 | 1.52 | 12 | 6.6 | 190 | 10/10, 10/10 |
| JavaScriptCore C-loop | 378 (473) | 75.2 | 17.2 (33.4) | 6.4 | 0.72 | 27.2 | 36.5 | 226 | 10/10, 10/10 |

x86-64:

| engine | first run ms, median (max) | first run peak working set MB | later start: boot + slim load ms, median (max) | first `n` ms | warm `n` ms each | later start peak working set MB | later start peak private MB | BotGuard offline run ms | players ok, files identical |
|---|---|---|---|---|---|---|---|---|---|
| QuickJS-NG | 531 (559) | 53.2 | 10.8 (37.5) | 4.8 | 2.30 | 9.2 | 5.3 | 170 | 10/10, 10/10 |
| Escargot | 809 (1271) | 64.9 | 11.8 (38) | 6.1 | 1.32 | 15.9 | 11 | 196 | 10/10, 10/10 |
| JavaScriptCore JIT | 351 (423) | 122.1 | 23.2 (41.3) | 7.5 | 0.37 | 48.8 | 278.5 | 156 | 10/10, 10/10 |
| JavaScriptCore baseline JIT | 345 (430) | 122.4 | 23.5 (41.9) | 7.4 | 0.38 | 37.8 | 125 | 156 | 10/10, 10/10 |
| JavaScriptCore JIT slim | 351 (433) | 127.7 | 24.1 (42.3) | 7.2 | 0.38 | 43.4 | 139 | - | 10/10, 10/10 |
| JavaScriptCore JIT mimalloc | 349 (435) | 124.3 | 25 (42) | 7.3 | 0.38 | 47.4 | 135.3 | - | 10/10, 10/10 |
| JavaScriptCore no JIT | 358 (448) | 67 | 17.3 (35) | 6.5 | 0.60 | 27.6 | 275.3 | 194 | 10/10, 10/10 |

Reading:

- The slim flow removes most of the difference between engines. Later starts are 11-25 ms on every build for the median player (up to 42 ms for the largest slim file), where the
  cached full player took 0.2-1.3 s depending on engine.
- **i686 (balance)**: QuickJS-NG. Fastest later start, 8 MB working set against 12 MB (Escargot) and 27 MB
  (JavaScriptCore C-loop), first run in the middle (0.52 s against 0.36 s and 0.67 s). JavaScriptCore's C-loop is
  quicker on the first run and on repeated solves but costs three times the memory at rest and 75 MB at its peak.
- **x86-64 (time first)**: there is no longer a clear time winner. JavaScriptCore with JIT wins the once-per-player
  first run (0.34 s against 0.51 s), repeated solves (0.35 ms against 2.2 ms each) and BotGuard by about 15 ms;
  QuickJS-NG wins every later start (10.5 ms against 23 ms, because its runtime is created faster). For a session
  that starts the engine, loads the slim player, solves a handful of challenges and runs BotGuard once, the two are
  within a few milliseconds of each other; JavaScriptCore pulls ahead only past roughly eight solves per start.
  It pays for that with 40-125 MB working set against 8-53 MB and a 16-31 MB larger binary.
- The JIT tiers above baseline buy nothing here: baseline-only, slim and full JIT builds are within noise of each
  other on every column.

## Older player versions [M] [L]

Would the slicer have survived YouTube's past changes? `node harness/slicer/history-check.mjs --wide a8a2a618` downloads
(logged out, static files) the eight player versions in the reference solver's own test list - 2026-11-20 to
2026-12-03, all it keeps - and compares the native flow's answers with the expected values published there. Nothing
from our AST path is involved. Five variants per version, plus twelve more variants for one version.

Result after the fixes below: **52 of 52 files solved with the reference's answers**
(`results/2026-12-08/player-slim-history.jsonl`).

The first run of this check, with the slicer as it stood after the two fixture versions, solved 41 of 52. What
broke, all within two weeks of players:

| what changed in the player | versions affected | part that needed a change |
|---|---|---|
| name table written as an array instead of a split string | 1 of 8 (all its `*tcl` variants) | entry detection |
| dispatcher called as `(0,NAME)(a,b,..)` instead of `NAME(a,b,..)` | 1 of 8 (`tcl`) | entry detection |
| key taken from a global instead of the arguments | 1 of 8 (`es6_tcl`, `tv_es6_tcl`) | entry detection, solver tail |
| line break in the middle of the matched expression | 1 of 8 (`embed_tcl`) | entry detection (now on tokens, not text) |
| entry function declared inside a multi-variable `var` | 1 of 8 (`tv_tcl`) | entry detection |
| a needed `class X{}` declaration dropped from the slim file | 4 of 8 (`tv_es6`) | slim cut (our bug, not a YouTube change) |

Reading: the scan, the stubs and the recording never needed a change; `main`, `es6` and `tv` worked on every
version from the start. The entry detection is the fragile part and it is fragile in exactly the way the reference
solver is: every rule above already existed there, added by its maintainers as players changed, and we now carry
the same rules on tokens. Expect to follow the reference solver's entry rules whenever it changes them - a small,
well-defined piece (`findEntry`, about 100 lines) - rather than the whole slicer. A failed detection is loud
(`entry not found`), never a wrong answer.

Slim file sizes vary more than the two fixture versions suggested: 27-180 KB for most files, but 0.3-1.1 MB for
some `tv`/`es6` `tcl` variants, where the functions sit inside one huge `var` statement or in classes that the
cut keeps whole. They are correct, just less trimmed; splitting such statements is not done.

| player | date | variant | entry | first run ms | slim bytes | n = reference | sig = reference |
|---|---|---|---|---|---|---|---|---|
| 28c28ac0 | 2026-11-20 | main | qQ( (direct) | 498 | 43148 | yes | yes |
| 28c28ac0 | 2026-11-20 | tcl | Mb(36 | 537 | 152940 | yes | yes |
| 28c28ac0 | 2026-11-20 | es6 | uA( (direct) | 566 | 45695 | yes | yes |
| 28c28ac0 | 2026-11-20 | tv | lS( (direct) | 452 | 32235 | yes | yes |
| 28c28ac0 | 2026-11-20 | tv_es6 | MW( (direct) | 519 | 152283 | yes | yes |
| b485e332 | 2026-11-22 | main | $o( (direct) | 484 | 35152 | yes | yes |
| b485e332 | 2026-11-22 | tcl | g.Jf(72 | 535 | 159801 | yes | yes |
| b485e332 | 2026-11-22 | es6 | ZH( (direct) | 567 | 48848 | yes | yes |
| b485e332 | 2026-11-22 | tv | lS( (direct) | 440 | 30677 | yes | yes |
| b485e332 | 2026-11-22 | tv_es6 | LW( (direct) | 519 | 90665 | yes | yes |
| 92eef845 | 2026-11-23 | main | wC( (direct) | 488 | 38989 | yes | yes |
| 92eef845 | 2026-11-23 | tcl | ao(24 | 552 | 134704 | yes | yes |
| 92eef845 | 2026-11-23 | es6 | jI( (direct) | 575 | 43381 | yes | yes |
| 92eef845 | 2026-11-23 | tv | hS( (direct) | 447 | 29358 | yes | yes |
| 92eef845 | 2026-11-23 | tv_es6 | HW( (direct) | 519 | 49627 | yes | yes |
| 509ace55 | 2026-11-29 | main | cJ( (direct) | 498 | 36466 | yes | yes |
| 509ace55 | 2026-11-29 | tcl | jH(22 | 557 | 146900 | yes | yes |
| 509ace55 | 2026-11-29 | es6 | jo( (direct) | 571 | 47199 | yes | yes |
| 509ace55 | 2026-11-29 | tv | UQ( (direct) | 471 | 38715 | yes | yes |
| 509ace55 | 2026-11-29 | tv_es6 | DV( (direct) | 538 | 36448 | yes | yes |
| 13da8ba2 | 2026-11-30 | main | Fa( (direct) | 492 | 35550 | yes | yes |
| 13da8ba2 | 2026-11-30 | tcl | DM(29 | 554 | 130071 | yes | yes |
| 13da8ba2 | 2026-11-30 | es6 | Qt( (direct) | 569 | 33631 | yes | yes |
| 13da8ba2 | 2026-11-30 | tv | UQ( (direct) | 463 | 47719 | yes | yes |
| 13da8ba2 | 2026-11-30 | tv_es6 | GV( (direct) | 538 | 106318 | yes | yes |
| 6509f6ab | 2026-12-01 | main | gQ( (direct) | 509 | 35252 | yes | yes |
| 6509f6ab | 2026-12-01 | tcl | kp(38 | 567 | 147306 | yes | yes |
| 6509f6ab | 2026-12-01 | es6 | vI( (direct) | 577 | 33558 | yes | yes |
| 6509f6ab | 2026-12-01 | tv | RQ( (direct) | 461 | 36721 | yes | yes |
| 6509f6ab | 2026-12-01 | tv_es6 | BV( (direct) | 533 | 121137 | yes | yes |
| a8a2a618 | 2026-12-02 | main | jx( (direct) | 491 | 42325 | yes | yes |
| a8a2a618 | 2026-12-02 | tcl | yq(5 | 560 | 176539 | yes | yes |
| a8a2a618 | 2026-12-02 | es6 | LI( (direct) | 583 | 50105 | yes | yes |
| a8a2a618 | 2026-12-02 | tv | QQ( (direct) | 459 | 55985 | yes | yes |
| a8a2a618 | 2026-12-02 | tv_es6 | CV( (direct) | 544 | 271974 | yes | yes |
| a8a2a618 | 2026-12-02 | tcc | jx( (direct) | 490 | 42325 | yes | yes |
| a8a2a618 | 2026-12-02 | tce | jx( (direct) | 492 | 42325 | yes | yes |
| a8a2a618 | 2026-12-02 | es6_tcc | LI( (direct) | 580 | 50105 | yes | yes |
| a8a2a618 | 2026-12-02 | es6_tcl | tv( (global-key) | 635 | 312581 | yes | yes |
| a8a2a618 | 2026-12-02 | tv_tcl | mm(57 | 540 | 729589 | yes | yes |
| a8a2a618 | 2026-12-02 | tv_es6_tcl | gj( (global-key) | 635 | 1071538 | yes | yes |
| a8a2a618 | 2026-12-02 | phone | Je( (direct) | 324 | 39964 | yes | yes |
| a8a2a618 | 2026-12-02 | phone_tcl | oc(32 | 366 | 157970 | yes | yes |
| a8a2a618 | 2026-12-02 | plasma_es6 | vg( (direct) | 354 | 30929 | yes | yes |
| a8a2a618 | 2026-12-02 | embed | pn( (direct) | 346 | 36207 | yes | yes |
| a8a2a618 | 2026-12-02 | embed_tcl | Og(9 | 411 | 146242 | yes | yes |
| a8a2a618 | 2026-12-02 | house | EL( (direct) | 352 | 36417 | yes | yes |
| 3661b2b3 | 2026-12-03 | main | iQ( (direct) | 515 | 38709 | yes | yes |
| 3661b2b3 | 2026-12-03 | tcl | Qb(61 | 556 | 150627 | yes | yes |
| 3661b2b3 | 2026-12-03 | es6 | Vl( (direct) | 573 | 34959 | yes | yes |
| 3661b2b3 | 2026-12-03 | tv | PQ( (direct) | 465 | 35492 | yes | yes |
| 3661b2b3 | 2026-12-03 | tv_es6 | yV( (direct) | 543 | 182278 | yes | yes |

## Which player build to solve with [L] [M]

Question: the page of a session names one player build (often a `tcl` one), and the `tcl` builds are the ones
with the complicated entry forms. Can the client ignore that and always solve with a plain build, sending that
build's signature timestamp in the Innertube player request?

Entry form per build in the history set (52 files, `results/2026-12-08/player-slim-history.jsonl`) [M]:

| builds | files | entry form | slim size |
|---|---|---|---|
| `main`, `es6`, `tv`, `tv_es6`, `tcc`, `tce`, `es6_tcc`, `phone`, `plasma_es6`, `embed`, `house` | 39 | direct `x.set("alr","yes")` in all 39 | 29-55 KB (`tv_es6` up to 266 KB) |
| `tcl`, `es6_tcl`, `tv_tcl`, `tv_es6_tcl`, `phone_tcl`, `embed_tcl` | 13 | keyed call or global key in all 13 | 127 KB - 1.0 MB |

Live test, 2026-12-08, logged out, one video (`dQw4w9WgXcQ`), nine sessions, 1 MiB per media pull
(`node harness/ref/accept.mjs --client C --variant V --sabr-client none --mb 1`, rows in
`results/2026-12-08/variant-accept.jsonl`). "Accepted" means: player response OK, range request with the solved
`n` and signature returns 206, and the same request with the unsolved `n` or signature returns 403 [L]:

| client | build the page named | solved with / sts sent | player response | media request |
|---|---|---|---|---|
| `web` | `player_es6_tcl` | `main` / 20793 | OK | 206 (unsolved n: 403, unsolved sig: 403) |
| `web` | `player_es6` | `tcl` / 20793001 | OK | 206 |
| `web` | `player_es6` | `tv` / 20789 | OK | 206 |
| `tv_samsung` (TVHTML5 5.x, Tizen UA) | `tv-player-ias` | `tv` / 20793 | OK, 27 formats | 206 |
| `tv_samsung` | `tv-player-ias` | `main` / 20789 | OK, 27 formats | 206 |
| `tv_simply` | `player_es6_tcl` | `main` / 20789 | OK, 27 formats | 206 |
| `tv_simply` | `player_es6_tcl` | `tv` / 20789 | OK, 27 formats | 206 |
| `tv_downgraded` (TVHTML5 5.x, Cobalt UA) | `tv-player-ias` | `main` or `tv` / 20789 | UNPLAYABLE "The page needs to be reloaded." | - |
| `tv` (TVHTML5 7.x, Cobalt UA) | `tv-player-ias` | `main` / 20789 | UNPLAYABLE, same reason | - |

What this shows:

- The server deciphers by the timestamp that was sent, not by the build the page named. WEB, `tv_samsung` and
  `tv_simply` accept a plain build (`main` or `tv`) even when the page named a `tcl` build, and across families
  (WEB solved with the TV build).
- Clients with the Cobalt user agent (`tv`, `tv_downgraded`) refuse every 5-digit timestamp, so they need a `tcl`
  build. `tv_samsung` differs from `tv_downgraded` only in user agent and device fields, returns the same 27
  formats, and accepts the plain builds.
- Two player versions were live during the test (`4478f82b`, `65ba00d2`); sessions got either one.

Consequence for the client: use `main` for WEB and `main` or `tv` for the TV family through `tv_samsung` or
`tv_simply`, and do not use the Cobalt clients. Then only the direct entry form is needed in normal operation, the
slim file stays around 30-55 KB, and the keyed and global-key rules become a fallback for the day a plain build is
refused.

Limits: one day, one IP, one video, logged out, one accepted pull per row. Whether the plain builds stay accepted
is YouTube's choice; the 403 / "needs to be reloaded" answers are the signal to fall back to the `tcl` build.

### Staying on an older player version [L]

Question: when a new player version breaks the slicer, can the client keep using the last version it could solve?
Live test, 2026-12-08, logged out, one video, 1 MiB per pull (`accept.mjs --player 28c28ac0`, rows in
`results/2026-12-08/old-player-accept.jsonl`). Player `28c28ac0` is from 2026-11-20 (timestamp 20777), 18 days and
at least seven player versions behind the ones the pages named that day (20789, 20793):

| client | solved with / sts sent | player response | media request |
|---|---|---|---|
| `web` | `main` of 28c28ac0 / 20777 | OK | 206 (unsolved n: 403, unsolved sig: 403) |
| `tv_samsung` | `main` of 28c28ac0 / 20777 | OK, 27 formats | 206 (403 / 403) |
| `tv_simply` | `tv` of 28c28ac0 / 20777 | OK, 27 formats | 206 (403 / 403) |

So an 18-day-old player is still served as a file and its answers are still accepted. A client can therefore keep
the last player version (id and slim file) that passed, and stay on it when a newer one fails. How long YouTube
keeps accepting an old timestamp is not known: 18 days is the oldest tested, not a limit that was found.

## Entry detection, second layer: loose candidates and a behaviour check [M]

The strict rules describe the statement shapes of today's players. They needed five small changes for two weeks
of history, so a second layer was added that does not depend on shapes.

1. **Loose candidates** (`entry.mjs` `findEntries`, `slicer.h` `looseEntries`). Any top-level function whose body
   mentions `alr` and `yes` at all: as strings anywhere in the body, or as name-table indices that spell
   set / alr / yes under one key (`T[v^N]`, `T[v+N]`, `T[v-N]`, either side). Each such function is offered plainly,
   with the leading numbers of every call site found for it, with the key itself, and after setting the global its
   key is read from. `let` / `const` function declarators count as well. At most 64 candidates.
2. **Behaviour check** (`driver.js` `yt_entry_check`). The lazy player gets one extra line, a probe hook
   (`_result.probe=function(c){return eval(c)}`), so a candidate call can be evaluated inside the player's own scope.
   A candidate passes only if all of this holds:
   - it returns an object with `set` and `get`, and `get("alr")` is `"yes"`
   - `n`: the result is a different, non-empty string that does not contain the input; the same input gives the same
     result; another input gives another result
   - signature: an input of 107 distinct characters comes back as a selection of those characters in another order,
     and a second, unrelated input comes back rearranged in exactly the same way
3. **Flow** (`main.cpp`, stage `entry_check`). The candidate list is the strict answer first (if there is one), then
   the loose ones. The first candidate is checked in the engine that is already loaded for recording. If it fails,
   the others are tried, each in a clean engine, one engine alive at a time; the lazy file is rebuilt around the
   winner and checked again before recording. If nothing passes, a strict answer is kept unchecked (the check itself
   may be what broke); with no strict answer the run fails with the reason.

Results, QuickJS-NG i686 unless noted:

| test | result |
|---|---|
| Strict answer passes the check (Node prototype, 10 fixtures + 52 history files; `entry-check.mjs`) | 62 of 62 |
| Loose search alone, strict rules off: first candidate that passes is the strict answer (same files) | 62 of 62 |
| Wrong candidates offered by the loose search in those runs / accepted by the check | 475 / 0 |
| Candidates per file | plain builds 2-4, `tcl` builds 8-64 |
| Native, strict rules on: history files solved with the reference solver's answers (`history-check.mjs`) | 52 of 52 |
| Native, strict rules off (`--no-strict`): same | 52 of 52 |
| Native lazy and slim files byte-identical to the prototype's, 10 fixtures, all 11 engine builds | 110 of 110 |
| Same with `--no-strict` on QuickJS-NG x86 / x64, Escargot x86, JSC cloop x86, JSC JIT x64 | 50 of 50 |
| Changed players (`entry-mutate.mjs`, below): strict rules find nothing, flow still gives the untouched file's answers | 14 of 14 |
| Changed players where nothing sets `alr` any more: run fails instead of guessing | 4 of 4 |

Changed players: every `x.set("alr","yes");` statement of a real player is rewritten to `x["set"]("alr","yes")`,
to `0,x.set("alr","yes")`, to `if(x){x.set("alr","yes")}`, or the entry is moved into a `let` function; four builds
(`main`, `es6`, `tv`, `tv_es6` of player 3661b2b3). In all 14 cases the strict rules find no entry and the loose
search plus check finds the right function. With `"alr"` renamed the remaining candidate is rejected ("no candidate
passed") and nothing is written.

Cost:

| | normal path (first candidate passes) | strict rules off |
|---|---|---|
| `entry_check` stage | 9-27 ms, median 14 ms | - |
| first run, plain builds (39 history files) | median 551 ms, max 609 ms | median 1.0 s, max 1.6 s |
| first run, `tcl` builds (13 history files) | median 650 ms, max 689 ms | median 3.5 s, max 9.7 s |
| first-run peak private memory (10 fixtures) | 49.0 MB | 51.7 MB |

The later-start path (cached slim file) is unchanged: the check runs only when a slim file is built.

What this does and does not cover:

- Covered: the entry function keeps its role but its shape changes (other statement form, nesting, another way to
  call `set`, key passed differently among the forms tried, `let`/`const`). With the plain builds recommended in the
  section above, the loose list is 2-4 functions, so even the fallback costs about a second.
- Not covered: the entry is no longer a top-level plain function (arrow function, class method, nested function);
  the strings `alr` / `yes` disappear or are built at run time; the name table is neither a `split` string nor a
  large array in the first 30 statements; the key reaches the function in a way that is none of: call-site
  numbers, the key itself, one global. In those cases the run fails with a clear message rather than a wrong answer.
- The solver tail's protocol (`set("n")`, call the first prototype method, `get("n")` / `get("s")`) is fixed text
  from the reference solver. If YouTube changes that protocol, both the tail and the check need the new one.
- Slow case: with strict rules off, a `tcl` build with the entry late in the list loads the lazy player once per
  rejected candidate (up to 37 times here). Reusing one engine for the rejections would cut this, at the price of
  trusting a player that wrong calls have touched; not done.

## Player cache with last-good fallback [M] [L]

What a client keeps between starts, as a harness scenario (`main.cpp` `scenarioPlayerCache`):

- `<dir>/<player id>.slim.js`, one per player version, and `<dir>/state.txt`:
  `good <id> <sts>` lines, newest first, at most three; `bad <id> <reason>` lines, at most eight.
- `player-cache <dir> <id> [player.js] [challenges.json solutions.json] [--retry]` decides which version answers:
  1. `<id>` is listed good and its slim file loads and solves: use it (`cached`). No player file is needed.
     A slim file that fails is rejected and rebuilt if the player file is at hand.
  2. Otherwise, if `<id>` is not listed bad (or `--retry` is given) and the player file is given: build it with the
     full flow (scan, entry check, record, slim, verify). On success it becomes the newest good version (`built`).
     On failure it is listed bad with the failing stage as the reason.
  3. Otherwise the newest other good version whose slim file still works answers (`fallback`).
  The `in_use` stage reports `{id, sts, source, wanted, reason}`. The host must send that `sts` in the Innertube
  player request: the server enciphers for the timestamp it is sent.
- A version listed bad is not built again on later starts (45 ms instead of 760 ms). `--retry` is for when
  something changed: an app update, or a set time has passed.
- `player-cache-demote <dir> <id> [reason]` is the host's feedback channel: if the media server keeps refusing a
  version's answers, the host demotes it and the next start falls back.
- With no good version at all the run fails and says why; nothing is answered.

Offline test (`harness/slicer/cache-check.mjs`, rows in `results/2026-12-08/player-cache.jsonl`). A is the real
player of 2026-11-20, B a newer real player; "B broken" is B with its `alr` markers renamed, a stand-in for a
player the slicer cannot handle. Every step checks that the answers are exactly those of the version reported in
use. QuickJS-NG i686:

| step | situation | in use | source | ms | peak MB |
|---|---|---|---|---|---|
| 1 | empty cache, B broken | none: run fails with the reason | - | 733 | 46.0 |
| 2 | empty cache, A arrives | A / 20777 | built | 668 | 44.7 |
| 3 | next start, A, no player file | A | cached | 47 | 2.4 |
| 4 | B arrives, broken | A | fallback | 763 | 46.2 |
| 5 | next start, B still broken: not tried again | A | fallback | 45 | 2.5 |
| 6 | B tried again with `--retry`, now the real file | B / 20790 | built | 678 | 44.5 |
| 7 | next start, B | B | cached | 45 | 3.3 |
| 8 | host demotes B ("media server answered 403"), next start | A | fallback | 47 | 2.3 |
| 9 | B allowed again with `--retry` | B | built | 674 | 44.4 |
| 10 | B's cached file damaged, player file at hand: rejected and rebuilt | B | cached | 666 | 43.9 |
| 11 | B's cached file damaged, no player file | A | fallback | 48 | 2.7 |

11 of 11 steps as expected on QuickJS-NG x86 and x64, Escargot x86, JSC cloop x86 and JSC JIT x64.

Live test (`accept.mjs --cache DIR`, rows in `results/2026-12-08/player-cache-live.jsonl`): the acceptance script
asks the cache which version answers, sends that version's timestamp, and has the cache solve the challenges of the
format URL with the slim file. `--break-player` hands the cache the page's current player with its `alr` markers
renamed. Logged out, one video, 1 MiB per pull, first media request 4.5 s after the player response (see below):

| client | situation | version in use / sts sent | page's version / sts | media request |
|---|---|---|---|---|
| `web` | cache seeded with the 18-day-old player | 28c28ac0 / 20777 (built) | - | 206 |
| `web` | current player cannot be handled | 28c28ac0 / 20777 (fallback) | 4478f82b / 20789 | 206 |
| `web` | next start, current player listed bad | 28c28ac0 / 20777 (fallback, 52 ms) | 4478f82b / 20789 | 206 |
| `web` | current player tried again, real file | 4478f82b / 20789 (built) | 4478f82b / 20789 | 206 |
| `tv_samsung` | cache seeded with the 18-day-old player | 28c28ac0 / 20777 (built) | - | 206 |
| `tv_samsung` | current player cannot be handled | 28c28ac0 / 20777 (fallback) | 4478f82b / 20789 | 206 |

In all six the same request with the unsolved `n` or signature got 403. These are also the first live requests
answered by the slim flow itself; the earlier live rows used the full solver.

### A format URL is refused during the first seconds [L]

Found while doing the above: with the slim flow the answers are ready about 0.6 s after the player response, and
the media server then answers 403 to a correctly solved URL. The same URL is accepted a few seconds later. Rows in
`results/2026-12-08/gvs-delay.jsonl` and `player-cache-live-3200ms.jsonl` (`accept.mjs --gvs-delay MS`,
`--gvs-retry MS`), `web` and `tv_samsung`, old and current player:

| first media request, time after the player response | accepted |
|---|---|
| 0.6 - 2.5 s | 0 of 7 |
| 3.0 - 3.2 s | 5 of 9 |
| 4.0 - 10 s | 12 of 12 |
| refused at 1.1 - 1.2 s, same URL again 3 s later | 2 of 2 |

The full solver never showed this because it needed about 10 s per player. Consequence for the client: do not
send the first media request before about 4 s after the player response, and treat a 403 in the first seconds as
"too early": retry the same URL after a short wait before blaming the player version. Only repeated refusals after
that are a reason to demote the version. What the server actually waits for is not known; the rule is measured on
one day, one IP, one video, logged out.

## Update 2026-12-10: players that came out after the code was written [M] [L]

Nothing in the slicer was changed for this. Two days after the last code change YouTube served two new player
versions: `98ec7f09` (timestamp 20794) and `b6fad11a` (20795, seen on one WEB session). The reference solver had
no new commits (still `5af8de3`, 2026-12-05), so it has no answers for them; the comparison is against our full
(AST) solver.

| test on 98ec7f09, all 34 build variants the reference's path list knows | result |
|---|---|
| Prototype: lazy, trimmed and slim files give the full solver's answers on 37 challenges | 34 of 34 |
| Native (QuickJS-NG i686): flow passes, files byte-identical to the prototype | 34 of 34 |
| Same with the strict rules off (`--no-strict`) | 34 of 34 |
| Strict answer passes the behaviour check; loose search alone finds the same entry; wrong candidates accepted | 34 of 34; 34 of 34; 0 of 244 |
| Entry form: 26 plain variants / 8 `tcl` variants | direct in all 26 / keyed or global key in all 8 |
| Slim size: plain variants / `tcl` variants | 30-115 KB / 133 KB - 1.1 MB |
| First run, median / max; later start, median | 479 ms / 743 ms; 10.5 ms |

Live, logged out, one video, through the player cache, first media request 4.5 s after the player response
(`results/2026-12-10/latest-live.jsonl`):

| client | player / sts sent | player response | media request |
|---|---|---|---|
| `web` | `main` of b6fad11a / 20795 (built) | OK | 206 (unsolved n: 403, unsolved sig: 403) |
| `tv_samsung` | `main` of 98ec7f09 / 20794 (built) | OK, 27 formats | 206 (403 / 403) |
| `tv_simply` | `tv` of 98ec7f09 / 20794 (built) | OK, 27 formats | 206 (403 / 403) |
| `web` | `main` of 28c28ac0 / 20777, now 20 days old | OK | 206 (403 / 403) |
| `tv_samsung` | `main` of 28c28ac0 / 20777, now 20 days old | OK, 27 formats | 206 (403 / 403) |

Rows: `results/2026-12-10/latest-native-strict.jsonl`, `latest-native-loose.jsonl`, `latest-entry-check.jsonl`.
The player files themselves are not in the repository (`build/work/latest/`); they can be fetched again from
`https://www.youtube.com/s/player/98ec7f09/<path>` while YouTube keeps them.

## Limits and open items

- [N] ARM32 numbers. Everything above is this x86 PC. The scan is plain byte loops and hash tables, so it should
  scale with CPU speed like any native code; the lazy load scales like the engine's parser.
- Entry detection: the strict rules follow the AST solver's rules. When they miss, the loose candidates and the
  behaviour check take over (section above); what that layer does not cover is listed there.
- [N] Players older than 2026-11-20 were not tested; the reference list does not keep them.
- The cache scenario keeps slim files of versions that dropped off the good list (the harness has no delete); a
  client should remove them. How long YouTube accepts an old timestamp is not known (18 days is the oldest tested),
  so the fallback buys time, not a fix.
- The recorded set comes from one `n` and one signature. 36 further challenges hit nothing new on any player, but
  an input-dependent branch into an unrecorded function is possible in principle; the rejection and rebuild above
  covers it.
- Stubs report `length` 0 and a different `toString()`. No player code that the solver reaches depends on either
  (answers are equal), but it is a behavioural difference.
- Functions shorter than 80 bytes, arrow functions, async and generator functions and classes are left as they are
  (`es6` players keep more eager code in the lazy file for that reason; the slim file is unaffected).
