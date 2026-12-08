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
| Hermes | 940 / 977 / 757 | fails | 140 / 143 / 122 | - | lazy and slim files fail: no local `eval` |

Hermes could only use this with a different stub mechanism (it cannot compile a body in the wrapper's scope). Not
pursued.

## What a device would do [I]

First time a player version is seen (once per player update, result cached on disk):
1. native token scan of the player -> entry call + lazy file,
2. load the lazy file, solve one `n` and one signature (measured above: 220-335 ms, 26-33 MB peak on this PC),
3. native emit of the slim file from the recorded set; store it.

Every later start: load the slim file (3-17 ms, under 6 MB here).

Safety net: a slim file never returns a wrong answer by omission - a function that was cut throws
`lazy player: a function that was trimmed away got called`, at which point the device falls back to the lazy file
(which contains everything) and re-records.

## Limits and open items

- [N] The scan runs in Node here. Its native cost (time and memory on i686, later ARM32) is not measured yet; the
  native port is the next step.
- [N] ARM32 numbers. Everything above is this x86 PC.
- [I] Entry detection copies the AST solver's current heuristics. When YouTube changes the player shape both need
  updating; the text version is as brittle as the tree version, not more robust.
- The recorded set comes from one `n` and one signature. 36 further challenges hit nothing new on any player, but
  an input-dependent branch into an unrecorded function is possible in principle; the fallback above covers it.
- Stubs report `length` 0 and a different `toString()`. No player code that the solver reaches depends on either
  (answers are equal), but it is a behavioural difference.
- Functions shorter than 80 bytes, arrow functions, async and generator functions and classes are left as they are
  (`es6` players keep more eager code in the lazy file for that reason; the slim file is unaffected).
