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

1. **Entry detection** (`entry.mjs`). Finds the function the solver calls, the same way the AST solver does but on
   text: either the statement `x.set("alr","yes");` at the top level of a plain function (`main`, `es6`, `tv`,
   `tv_es6`), or, for `tcl`, the string table (`'..}..'.split("}")`), the call `x[T[h^P]](T[h^A],T[h^B])` whose
   indices spell set/alr/yes, and a call site `NAME(a,b,` with `a^b == h`. The solver's preamble and tail are fixed
   text (`solver-template.json`, 978 + 1781 bytes); only the entry call differs between players.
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
| 3661b2b3-tv_es6 | 2831 | 40 | 7,839 | 30,032 | yes | yes |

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
| 05692067-es6 | jw( (direct) | 77.3 | 15.2 | 347.9 | 9.1 | 69.5 | 564.8 | 48.3 | identical | identical | 10.1 | 4.8 | 2.2 | yes |
| 05692067-main | aQ( (direct) | 82.3 | 23.6 | 252.2 | 8.7 | 80.7 | 489.7 | 43.8 | identical | identical | 10.1 | 4.8 | 2.1 | yes |
| 05692067-tcl | tj(57 | 95.8 | 24.8 | 253.1 | 21.8 | 83.8 | 527.8 | 48.3 | identical | identical | 23.1 | 11.4 | 4.1 | yes |
| 05692067-tv | QQ( (direct) | 77.1 | 19.8 | 244.7 | 4.9 | 65.3 | 450.8 | 42.3 | identical | identical | 11.9 | 2.5 | 2.0 | yes |
| 05692067-tv_es6 | AV( (direct) | 57.9 | 14.7 | 337.9 | 5.6 | 62.2 | 520.7 | 44.7 | identical | identical | 10.9 | 2.5 | 1.9 | yes |
| 3661b2b3-es6 | Vl( (direct) | 68.6 | 15.5 | 350.1 | 10.7 | 69.8 | 566.3 | 48.5 | identical | identical | 9.8 | 5.8 | 2.9 | yes |
| 3661b2b3-main | iQ( (direct) | 81.8 | 24.2 | 252.3 | 10.7 | 81.8 | 493.0 | 43.4 | identical | identical | 10.1 | 5.9 | 3.0 | yes |
| 3661b2b3-tcl | Qb(61 | 95.7 | 25.0 | 252.9 | 20.4 | 84.3 | 523.2 | 47.7 | identical | identical | 19.1 | 10.7 | 3.6 | yes |
| 3661b2b3-tv | PQ( (direct) | 66.8 | 19.7 | 246.3 | 6.2 | 65.7 | 443.6 | 41.9 | identical | identical | 12.4 | 3.5 | 3.0 | yes |
| 3661b2b3-tv_es6 | yV( (direct) | 57.8 | 14.8 | 338.9 | 6.1 | 60.6 | 520.5 | 45.0 | identical | identical | 11.3 | 3.5 | 2.8 | yes |

For comparison, the path used until now, same machine, same engine, `tcl` player: AST preprocess 12.4 s (7.9 s on
`main` in an earlier, quieter run) with a 146 MB peak, then 0.45-0.57 s and 59-73 MB on every later start.

Where the first-run time goes: about half is the engine parsing the lazy file's skeleton (stubs plus the statements
that are not functions; more on `es6` players because classes stay eager), a third is the two native passes.
Where the first-run memory goes: about 20 MB is the token array and analysis held by the scanner while the engine
(about 25 MB) loads the lazy file. Dropping the scanner before the engine starts and scanning again afterwards
would trade roughly 80 ms for roughly 15 MB; not done.

Safety net: a slim file never returns a wrong answer by omission - a function that was cut throws
`lazy player: a function that was trimmed away got called`, at which point the device falls back to the lazy file
(which contains everything) and records again. That fallback is described, not implemented, in the harness.

## All engines with the slim flow [M]

`node harness/slicer/native-check.mjs --exe build/harness/bt-<engine>.exe` on all ten fixture players per engine build
(harnesses rebuilt with `scripts/build-all-harness-win.cmd`; rows in `results/2026-12-08/player-slim-engines.jsonl`).
Medians are over the ten players, maxima are the worst player (always a `tcl` or `es6` variant). "Later start"
includes creating the engine and loading the shim (no solver bundle). Working set is used for memory because
JavaScriptCore commits a few hundred MB of address space it never touches, which makes private bytes misleading
for it; both are shown for later starts. BotGuard is the existing offline fixture run (`bg fixtures/2026-12-06`),
whole process, of which about 100 ms is timer waits the challenge imposes on every engine.

i686:

| engine | first run ms, median (max) | first run peak working set MB | later start: boot + slim load ms, median (max) | first `n` ms | warm `n` ms each | later start peak working set MB | later start peak private MB | BotGuard offline run ms | players ok, files identical |
|---|---|---|---|---|---|---|---|---|---|
| QuickJS-NG | 515 (560) | 52.1 | 11.4 (23.6) | 4.8 | 2.23 | 8.2 | 4 | 193 | 10/10, 10/10 |
| Escargot | 665 (923) | 56.9 | 12.6 (29.5) | 7 | 1.34 | 11.9 | 6.5 | - | 10/10, 10/10 |
| Escargot (munmap) | 678 (925) | 51.8 | 12.8 (29.8) | 7.3 | 1.48 | 11.9 | 6.4 | 190 | 10/10, 10/10 |
| JavaScriptCore C-loop | 362 (430) | 75.1 | 16.8 (28.3) | 6.3 | 0.68 | 27.1 | 36.3 | 226 | 10/10, 10/10 |

x86-64:

| engine | first run ms, median (max) | first run peak working set MB | later start: boot + slim load ms, median (max) | first `n` ms | warm `n` ms each | later start peak working set MB | later start peak private MB | BotGuard offline run ms | players ok, files identical |
|---|---|---|---|---|---|---|---|---|---|
| QuickJS-NG | 509 (556) | 53.3 | 10.5 (22.9) | 4.8 | 2.20 | 8.1 | 4.3 | 170 | 10/10, 10/10 |
| Escargot | 771 (1218) | 65.7 | 12.1 (28.1) | 6.4 | 1.19 | 15.9 | 11 | 196 | 10/10, 10/10 |
| JavaScriptCore JIT | 347 (400) | 122.8 | 23.1 (34.6) | 7.3 | 0.35 | 49 | 278.6 | 156 | 10/10, 10/10 |
| JavaScriptCore baseline JIT | 337 (420) | 121.9 | 22.7 (34.6) | 7.3 | 0.35 | 38.1 | 127.4 | 156 | 10/10, 10/10 |
| JavaScriptCore JIT slim | 337 (416) | 125.1 | 22.7 (34.6) | 7.4 | 0.37 | 42.9 | 133.2 | - | 10/10, 10/10 |
| JavaScriptCore JIT mimalloc | 343 (406) | 125.6 | 22.8 (34.4) | 7.3 | 0.35 | 47 | 131.6 | - | 10/10, 10/10 |
| JavaScriptCore no JIT | 353 (412) | 68.5 | 17.4 (28.6) | 6.4 | 0.57 | 27.6 | 275.3 | 194 | 10/10, 10/10 |

Reading:

- The slim flow removes most of the difference between engines. Later starts are 10-23 ms on every build, where the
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

## Limits and open items

- [N] ARM32 numbers. Everything above is this x86 PC. The scan is plain byte loops and hash tables, so it should
  scale with CPU speed like any native code; the lazy load scales like the engine's parser.
- [I] Entry detection copies the AST solver's current heuristics. When YouTube changes the player shape both need
  updating; the text version is as brittle as the tree version, not more robust.
- The recorded set comes from one `n` and one signature. 36 further challenges hit nothing new on any player, but
  an input-dependent branch into an unrecorded function is possible in principle; the fallback above covers it.
- Stubs report `length` 0 and a different `toString()`. No player code that the solver reaches depends on either
  (answers are equal), but it is a behavioural difference.
- Functions shorter than 80 bytes, arrow functions, async and generator functions and classes are left as they are
  (`es6` players keep more eager code in the lazy file for that reason; the slim file is unaffected).
