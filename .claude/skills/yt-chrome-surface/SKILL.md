---
name: yt-chrome-surface
description: Keep BoxTube's JavaScript shim answering like the Chrome it claims to be, for YouTube's BotGuard / PO-token attestation. Use when moving the shim to a newer Chrome (User-Agent and captured interface data), when integrity-token grades rise above 60 (61, 63-66) or some challenges return no token at all, or when YouTube changes what the BotGuard program asks about the browser. Covers the capture and regeneration commands, the offline self-tests, how to read each grade, and how to trace a challenge in the shim against real Chrome.
---

# Chrome surface data for BotGuard (BoxTube)

The shim (`harness/js/dom.js` + generated `harness/js/dom-ifaces.js`) must answer three kinds of question exactly
like the Chrome named in its User-Agent. All three were found on 2026-12-10 (`report/notes-acceptance.md` §11, §12).
For the token recipe, the acceptance probe and engine issues use the `yt-pot-debug` skill.

Rules: logged-out sessions only, low request volume, no account cookies or personal data in any request, and do
not start background bridge or localhost servers without asking the user. Run one live sampler at a time (two at
once raised the no-token rate and they overwrite each other's work directory unless given `--tag`).
Node lives in `tools/node` (add it to PATH). Run everything from the repository root.

## 1. What the program asks, and what a wrong answer costs

| Question | Wrong answer | Seen as |
|---|---|---|
| **Type probes.** It evals 5-6 expressions per challenge (`document.createElement('img')`, `document.createElement('div').style`, `document.createEvent('MouseEvents')`, `window`, `screen`, `history`; names chosen per challenge), reads one property of each and takes its type: typeof, but `"null"` for null and `"array"` for an Array. The answers are folded into the key that decrypts the program's own bytecode. | The bytecode decodes wrongly and the program stops before its checks. | **No integrity token** on that challenge, every time, also offline. |
| **Interface names.** `Object.getOwnPropertyNames(iframeWindow)`, then ten interfaces picked from it plus four constant ones (SpeechSynthesisEvent, HTMLVideoElement, WebGL2RenderingContext, SpeechSynthesis); own property names of each prototype, in order. Nine of the ten are fixed by the challenge and judged; the first is picked with `Math.random` and is not. | One flag for "some judged interface is wrong". | **+3 or +4 bytes** (63/64; 66 when WebGL2RenderingContext is also among the nine). |
| **Does the interface exist.** Same sampling; includes Chrome's aliases (`webkitURL`, `WebKitCSSMatrix`, `webkitSpeechRecognition`, ... 11 of them) which are the same function under a second name. | The slot is empty. | Same **+3** as above. |

The grade is the base64url-decoded length of the att/log integrity token; it exists only in the server's answer,
so **a grade can only be measured live**. Whether the program runs to the end can be tested offline.

Reading grades (V8 reference or any engine, they agree):

- 60: clean. Real Chrome 159 gave 60 on 8 of 8 challenges, and still 60 with WebGL or the navigator extras removed.
- 61: 25 of 60 challenges before the fixes, 4 of 20 with the aliases added, 1 of 20 with the type table, 0 of 44
  once arrays were told apart from list objects. A returning 61 means a type or a name is wrong somewhere; run §3.
- 63, 64, 66: an interface list or alias is wrong or missing. Run §3, then `att-perturb.mjs` (§4).
- 63 on a native engine while V8 grades the same challenge 60: a sampled language built-in (String, a typed
  array, Iterator, the engine's own DOMException, ...) lists its property names in another order than Chrome, or has
  names of its own. V8 cannot show this. Run `node harness/ref/iface-check.mjs --exe <harness>`; the result must
  equal the V8 run. The fix lives in `ifAlignBuiltin` / `ifOrderNote` in `harness/js/dom.js`. Expect this after
  an engine upgrade (new built-in members) as well as after a Chrome upgrade.
- 61 where real Chrome grades the same challenge 60 (`att-pair.mjs`): a challenge-specific test the shim answers
  differently. Found so far: the layout test (nested inline spans, `insertBefore`, `children`, `offsetLeft`);
  `node harness/ref/layout-check.mjs` covers it. About one challenge in a hundred grades 61 in Chrome itself.
- 65: seen once in 44 after the fixes, on V8 and JavaScriptCore alike; cause unknown.
- No token: a type probe answered wrongly (§4, "stopped early"), or the request failed.
- Media servers accepted 60-64 and refused 66+ (2026-12-08). The client rule stays: over 64 bytes or no token →
  fetch the page again and use the new challenge.

## 2. Moving to a new Chrome version

Do this when the installed Chrome has updated, or when grades drift up and §3 shows nothing wrong. Chrome 158
data with a 158 User-Agent and 159 data with a 159 User-Agent graded the same on 2026-12-10, so a version behind
is tolerated for now; data and User-Agent must name the same version.

```
node harness/ref/chrome-oracle.mjs --headful --eval harness/js/experiments/oracle/dump-interfaces.js > build/work/chrome-interfaces.json
node harness/ref/gen-dom-ifaces.mjs            # writes harness/js/dom-ifaces.js, prints the Chrome version
node harness/ref/type-check.mjs                # shim vs Chrome: type of every property of 17 expressions
node harness/ref/att-offline.mjs               # every saved challenge must run to the end
```

Then change the major version in the User-Agent strings (search for `Chrome/1`): `harness/js/dom.js`,
`harness/native/platform_win.cpp`, `harness/ref/att.mjs`, `accept.mjs`, `net.mjs`, `node-ref.mjs`,
`scripts/capture-fixtures.mjs`, `harness/js/experiments/chrome-globals.js`. Rebuild the native harnesses
(`cmd //c "scripts\\vsenv.cmd x86 scripts\\build-all-harness-win.cmd x86"`, same for x64) and run §5.

Keep the previous capture (`build/work/chrome-interfaces-before-update.json`) until the new one is verified; a
diff of the two shows what Chrome changed (158 → 159: 16 interfaces changed, 4 added, 1 removed).

The capture (`dump-interfaces.js`) records, from a real headful Chrome: every constructor on `window` with its
parent, statics and prototype members in order (`ifaces`); second names (`aliases`); the type of every accessor's
value on a fresh instance (`types`); the top window's own names with types (`win`); the own names of an element's
style (`css`); and the full name → type table of 17 expressions (`truth`, used only by `type-check.mjs`).
Use `--headful`: headless Chrome grades 62 and has a different surface.

## 3. Offline self-tests (no network)

- `node harness/ref/type-check.mjs [--all] [--expr "..."]`: 5,822 properties compared. Expected today: 8 known
  differences, all "object in Chrome, null in the shim" for neighbours of `document.body` /
  `document.documentElement` (first/last child, previous sibling) and `document.passive_signin`. Anything else is
  a regression. `BT_NO_REALM=1` tests the path of engines without a second realm.
- `node harness/ref/att-offline.mjs`: runs the saved challenges (`build/work/challenges/c001...`, 64 today) in
  the V8 reference without contacting YouTube; each must be `complete`. `--capture N` saves N more (one page
  fetch each). A challenge that stops early pinpoints a wrong type; see §4.
- `node harness/ref/iface-check.mjs`: `Object.getOwnPropertyNames(X.prototype)` in the shim against the
  capture. 954 of 962 identical; the 8 known differences (toStringTag of Function/Array/Number/Boolean/String,
  `Image`, `Event` +isTrusted, `Document` +location) did not cost a grade.

When a type is wrong: a member the shim does not implement gets its value from the type suffix in
`dom-ifaces.js` (`gattributes~o`; `ifDefault` in `dom.js`), so regenerating usually fixes it. A member the shim
does implement must return the right type itself (an Array where Chrome has a NodeList, HTMLCollection or
PluginArray is wrong: hand out a list object, see `listView` / `unArray` in `dom.js`). An expression the program
starts asking about that is not in the capture's `truth` list: add it there and to the instances `learn()` visits.

## 4. Live instruments

```
node harness/ref/att-sample.mjs --n 20 --tag -a --out results/<date>/iface-sample.jsonl     # grades + which interfaces were sampled
node harness/ref/att-perturb.mjs --n 1 --pairs --out results/<date>/iface-perturb.jsonl      # one challenge, each sampled interface disturbed in turn
node harness/ref/att-perturb.mjs --kinds first,last,add,drop,length,name,statics,enum,tag,proto,top
node harness/ref/att-ab.mjs --n 4 --set "" --exe build/harness/bt-quickjs-ng-x86.exe         # same challenge on V8 and on engines
node harness/ref/chrome-oracle.mjs --headful                                                 # real Chrome's grade: expect 60
```

`att-sample.mjs` rows carry `sampled` (15 names when every slot was filled; 14 means an interface the program
asked for does not exist in the shim: look at the window names and aliases). `att-perturb.mjs` showed what is
judged: moving or dropping a name costs the flag; an extra name at the end, constructor length/name/statics,
enumerability, toStringTag, the prototype chain and the top window did not.

**A challenge that stops early** (no token; `att-offline.mjs` says "stopped early"):

```
node harness/ref/att-offline.mjs --only c033 --probes --logs build/work/offlogs      # shim: register writes -> build/work/offlogs/c033.json
node harness/ref/chrome-oracle.mjs --headful --optrace --regtrace --no-trace --replay build/work/challenges/c033   # Chrome: build/work/optrace-chrome.json
```

Compare the `mix r<N> = <type> <value>` lines of the two files in order. The first difference that is not an
object dump is the wrong answer; just before it stand the expression (`document.createElement('img')`), the
property name and the type string, e.g. shim `"array"` against Chrome `"object"`. The run derails a few writes
later, when register 212 (the bytecode key) differs. `--replay` makes no att/log call, so it costs one page load.
`--pctrace` / `--pckey` log every instruction with the key when the register trace is not enough.

The tracer sets non-pausing conditional breakpoints (dispatch site, register setter recognised by its
`u==178||u==220` special case) and never edits the program, which hashes its own source. If YouTube ships a new
interpreter and the breakpoints find nothing, update the patterns in `harness/ref/optrace-common.mjs`
(`pcBreakpoint`, `writeBreakpoint`).

## 5. Verifying a change

1. §3 offline tests pass.
2. `att-sample.mjs --n 20`: expect 60 on nearly all, no missing tokens (30 of 30 at 60 on 2026-12-10).
3. `att-ab.mjs --n 4 --set "" --exe ...` for each engine build: identical grades on the same challenge.
   JavaScriptCore exes need their DLL directory first on PATH (`build/jsc/<arch>-<variant>/bin` and
   `tools/icu/<arch>/bin*`), one architecture per run; a wrong PATH shows as grade 0, not as an error.
4. `accept.mjs --exe build/harness/bt-quickjs-ng-x86.exe --client web` and `--client tv --sabr-client same`:
   the token run must read OK, the controls (none, random, corrupted) must not.
5. Write a dated section in `report/notes-acceptance.md`, keep raw rows in `results/<date>/`, update this skill
   and `yt-pot-debug` if a rule, a threshold or a command changed.

## 6. Pitfalls

- `harness/js/dom.js`, `harness/native/platform_win.cpp`, `harness/ref/node-ref.mjs` and `chrome-oracle.mjs` have
  CRLF line endings. `sed -i` and "normalise, edit, re-add" scripts rewrite the whole file; edit with the Edit
  tool or split on `\n` keeping each line's `\r`, and check `git diff --stat` afterwards.
- Bash heredocs eat backslashes; do not put regular expressions in an unquoted heredoc.
- Maps built in the capture script must be `Object.create(null)`: with `{}`, `"constructor" in map` is true and
  every object appears to have eleven extra properties.
- Moving a shim-only member onto a parent prototype can replace the parent's member for all other subclasses
  (that made `inputMode` throw on every element); `ifBoth` in `dom.js` keeps both behaviours.
- The shim's own code must not read child lists through the public `children` / `childNodes` properties; those
  hand out list objects. Use `kids(node)`.
- A grade from a single challenge proves little: about one challenge in fifty still grades 65, and before the
  fixes one in five graded 64-68.

## 7. Catching a rare grade (added 2026-12-10)

A grade that shows up once in fifty challenges cannot be studied unless the challenge is kept:

```
node harness/ref/att-pair.mjs --n 50 --out results/<date>/att-pair.jsonl        # Chrome and shim, same challenge and session
node harness/ref/att-ab.mjs --n 24 --set "" --exe build/harness/bt-quickjs-ng-x86.exe --keep build/work/kept   # engines; disagreements are kept
```

A pair's data stays in `build/work/pair/p<id>`; a kept engine disagreement in the `--keep` directory. Copy one to
`<store>/c001` (add `meta.json` with video, eventId, challenge, ua for a pair) and use `att-offline.mjs --store
<store> --probes --logs <dir>` and `chrome-oracle.mjs --replay <store>/c001 --optrace --regtrace` to compare the two
traces of the same program. Compare by value, not by register number, and against a second, ordinary challenge so
that the differences every challenge has (visible page, real frames, screen size) drop out. A kept challenge can be
re-graded live for at least an hour: `bt-<engine>.exe att <dir> --bind <video> --root .`. Copy kept challenges
before experimenting; do not let a script delete inside the keep directory.
