---
name: yt-pot-debug
description: Re-investigate YouTube PO-token / BotGuard attestation for BoxTube when minted tokens stop being accepted by media servers (StreamProtectionStatus pending/required, SABR stalls, integrity token longer than 64 bytes, att/log changes, new challenge format), or when porting the flow to a new engine or platform. Covers the working recipe, the integrity-token grade oracle, the Chrome-vs-shim bisection method and the tools in harness/ref.
---

# YouTube PO-token debugging (BoxTube)

Use when YouTube changes something and PO tokens minted by our embedded engine are no longer honoured, or when
porting to a new engine/OS. Rules: logged-out sessions only, low request volume, no account cookies or personal
data in any request, and do not start background bridge or localhost servers without asking the user.

Dated findings: `report/notes-acceptance.md` (section 9 is the state this skill was written from, 2026-12-08).
Raw runs: `results/<date>/acceptance-engines.jsonl`. Node lives in `tools/node` (add it to PATH).

## 1. Working recipe (WEB client, verified 2026-12-08 on QuickJS-NG, Escargot, JavaScriptCore, V8)

1. Fetch the watch page with one fixed User-Agent. Parse `ytcfg.set({...})` (`EVENT_ID`, `VISITOR_DATA`,
   `INNERTUBE_CONTEXT`, `INNERTUBE_CLIENT_VERSION`) and `window.ytAtN({'R': '...'})`, which holds
   `bgChallenge{program, globalName, interpreterUrl}` and the `challenge` string.
2. Before the interpreter runs, the page state must be in place: `yt.config_.EVENT_ID` from that same page,
   `document.URL`/`location` = the watch URL, `navigator.userAgent` = the fetch User-Agent, and the iframe and top
   windows expose the constructors of that same Chrome version (`harness/js/dom-ifaces.js`, see section 4).
3. Load the interpreter, then
   `vm.a(program, setupCb, true, undefined, telemetryCb, [[],[]], "", false, [f2,f1,f1,f2], undefined)`.
4. Inside `setupCb(snapshotFn)` call
   `snapshotFn(cb, [{e:"ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c:challenge}, undefined, webPoSignalOutput, undefined])`.
5. `POST /youtubei/v1/att/log` with `{context, challenge, engagementType, webResponse: snapshot,
   returnIntegrityToken:true}`; same User-Agent; headers `X-Goog-EOM-Visitor-Id`, `X-Youtube-Client-Name/Version`.
6. `webPoSignalOutput[0](integrityTokenBytes)` gives the minter; `minter(utf8(videoId))` is the PO token.
7. If the integrity token decodes to more than 64 bytes, or none came back, fetch the page again and repeat with
   the new challenge. The grade is fixed per challenge; retrying the same one never helps.

Code: glue `att_page/att_init/att_snapshot/att_minter/att_mint` in `harness/js/driver.js`; Node driver
`harness/ref/att.mjs` (`attPrepare`, `attMint`); native scenario `bt-<engine>.exe att <dir>` in
`harness/native/main.cpp` (makes the att/log call itself); end-to-end check `harness/ref/accept.mjs`.

## 1b. TVHTML5 (verified 2026-12-08)

TV is simpler. The `/tv` page embeds no challenge. Use the plain recipe: `jnn/v1/Create` challenge, snapshot,
`jnn/v1/GenerateIT`, mint (harness: `bt-<engine>.exe bg <dir> --live --bind ...`). **Bind the token to the
session's visitor data**, not the video id; a video-bound token is ignored on TV, and this plain-recipe token is
ignored on WEB. Grading still applies: a good run yields a 116-character video-bound token, a bad one 124+; take
a fresh challenge when it is longer than 120. Without a token TV stays "pending" and keeps serving for at least
a minute, so a broken token shows up later than on WEB. Check:
`node harness/ref/accept.mjs --exe <harness> --client tv --video aqz-KE-bpKQ --sabr-client same` and read
`sabr_pot_visitor_bound` against `sabr_no_pot` and `sabr_corrupted_visitor_pot`.

## 2. The grade oracle

The base64url-decoded length of the integrity token is the server's verdict on the snapshot.

- 60 bytes: clean Chrome. Each failed check adds 2 bytes (3 for a few, e.g. no `window.chrome`); at most three
  checks are shown; a missing `EVENT_ID` is a separate +2; a wrong or missing interface list among the nine the
  challenge picks adds 3 (4 or 6 on some challenges).
- Media servers honoured tokens minted from 60-64 bytes and refused 66+ (measured with degraded real Chrome and
  with our engines). Since 2026-12-10 (Chrome 159 data with value types) our engines grade 60: 43 of 44 fresh
  challenges, one 65 of unknown cause, the same on every engine. Real Chrome 159 graded 60 on 8 of 8.
- No token at all: the program stopped early because a property had the wrong type in the shim (it folds a few
  typeof answers into its bytecode key), or a hard failure such as an `about:blank` location. It was about one
  challenge in twelve before the type table; 0 of 44 after.
- 61, 63-66 or missing tokens coming back means the shim no longer answers like its Chrome: use the
  `yt-chrome-surface` skill (capture, regenerate, offline self-tests, tracing against real Chrome).
- The grade of one challenge is repeatable, and att/log accepts the same challenge again: compare shim variants
  on the SAME challenge with `node harness/ref/att-ab.mjs --set "" --set "exp.js" [--exe harness.exe]`.

A token-shaped string proves nothing, and neither does timedtext accepting it. Only the SABR probe counts:
`StreamProtectionStatus` 1 OK, 2 pending, 3 required, on a video where enforcement is on (`aqz-KE-bpKQ` was).
Always run the controls (no token, random, corrupted) in the same session; `accept.mjs` does.

## 3. Quick health check

```
node harness/ref/att.mjs --n 4                                   # V8 + shim: expect 60
node harness/ref/att.mjs --n 4 --exe build/harness/bt-quickjs-ng-x86.exe
node harness/ref/chrome-oracle.mjs                               # real Chrome: expect 60 (headless: 62)
node harness/ref/accept.mjs --exe build/harness/bt-quickjs-ng-x86.exe --client web --out results/<date>/acceptance-engines.jsonl
node scripts/summarise-attlog.mjs results/<date>/acceptance-engines.jsonl
```

Reading the outcome:

- Chrome oracle no longer 60/62 or mints nothing: the recipe changed. Diff what the page does (search base.js for
  `att/log`, `ENGAGEMENT_TYPE_`, the `vm.a(` call arity, `ytAtN`) and update section 1.
- Chrome fine, V8 + shim worse than 64: a shim fidelity problem (section 4).
- V8 + shim 64 but a native engine worse: an engine-level difference (section 5).
- Grades fine but SABR pending: the acceptance threshold moved; the remaining two checks must be found (section 4).

## 4. Finding what the server dislikes

Two instruments, used together. Change one thing, read the length, on several fresh challenges.

**Degrade real Chrome toward the shim.** `chrome-oracle.mjs --pre file.js` evaluates a script in the page before
the interpreter loads (examples in `harness/js/experiments/oracle/`). Anything Chrome can lose and stay at 60 does
not matter; anything that costs bytes must be right in the shim. Chrome is driven over `--remote-debugging-pipe`
(no listening port); `--headful` puts a real window off-screen.

**Degrade or repair the shim.** `att.mjs --extra file.js` loads an experiment after `dom.js` (examples in
`harness/js/experiments/`; `__bt_native(fn, name)` makes a stand-in print as native code). When a native engine
is worse than V8, make V8 behave like that engine one difference at a time (`experiments/h-engine-like-qjs.js`)
until V8's grade drops; that is how the time-zone check was found.

To know what to try, look at what the program reads:

- `att.mjs --trace`: every exception thrown inside the BotGuard VM with generated source and operands. A
  `reading 'apply'` error is a method the shim lacks; the arguments usually name it.
- `optrace-node.mjs` / `chrome-oracle.mjs --optrace`: every call/new/get/in the VM performs, written to
  `build/work/optrace-*.json`. Diff Chrome against Node to see where the shim answers differently. It works by
  non-pausing conditional breakpoints on the VM's op handlers and does not edit them (the VM hashes its own code).
- `att.mjs --logs` with `REF_PROBE=all`: every property read on shim objects and every missing one.
- `touched-diff.mjs --exe ...`: shim entry points hit in V8 versus a native engine.

What was found to matter (each costs a check): page must look like a hidden background tab (`document.hidden`
true, `visibilityState` "hidden", `hasFocus()` false, rAF never firing; a "visible" page gets frame-timing probes
a timer-driven host fails); `a.click()` must run `onclick`; `matchMedia("(any-pointer:fine)")` true;
`window.chrome` with `csi()`/`loadTimes()`; `navigator.webdriver` false; `EVENT_ID` present and from the same
page; screen and window geometry consistent; accessors that throw `TypeError: Illegal invocation` off-object,
print as `function get plugins() { [native code] }` and are not own properties of instances; `document.URL`
agreeing with `location`; `Date.prototype.toString()` ending in the zone's English long name consistent with the
offset (section 5).

Interface lists (found 2026-12-10, worth 4 bytes): per challenge the program picks about ten random constructors
from the iframe window plus a few fixed ones and hashes `Object.getOwnPropertyNames(X.prototype)`. The service
compares with the Chrome version in the User-Agent. `harness/js/dom-ifaces.js` holds all 962 interfaces of one real
Chrome and its User-Agent; `dom.js` exposes them (built on first read). To move to a newer Chrome:
`node harness/ref/chrome-oracle.mjs --eval harness/js/experiments/oracle/dump-interfaces.js > build/work/chrome-interfaces.json`,
then `node harness/ref/gen-dom-ifaces.mjs`, then set the same Chrome version in the User-Agent constants
(`harness/ref/net.mjs`, `att.mjs`, `accept.mjs`, `node-ref.mjs`, `harness/native/platform_win.cpp`) and rebuild.
A User-Agent of one Chrome with the lists of another fails again. If grades return to 64 everywhere, suspect this
first: Chrome moved on and the service stopped accepting the old version's lists.

What was shown not to matter (except: the property order of language built-ins DOES matter when the program samples one, see skill `yt-chrome-surface`): engine error-message wording (the program evals seven snippets, see
`experiments/errs.js`, yet QuickJS-NG, Escargot and JSC pass with their own wording); property order of built-in
prototypes; missing `Intl`/`WebAssembly`; `Error.stack` format; and in Chrome, removing
`navigator.connection/mediaDevices/keyboard/gpu/userActivation/permissions`, canvas, `performance.memory`,
script elements, `trustedTypes`, history length, inert `IntersectionObserver`/`Image`; in the shim, a `Notification`
interface with a working `permissions.query()`, and the order of the second realm's built-in prototypes.

## 5. Engine and platform checklist (new engine, new OS)

- `bt-<engine>.exe js harness/js/experiments/globals-probe.js --root .` and compare with
  `node harness/ref/run-js.mjs harness/js/experiments/globals-probe.js`. Look first at the `date:` line.
- **Time zone.** `String(new Date())` must read `... GMT+0200 (Eastern European Standard Time)`: correct offset
  and the CLDR English long name, standard or daylight as applicable. The host passes the names as
  `__BT_TZNAME = "std|dst"` before the shim loads (`plat_tznames()` in `harness/native/platform_win.cpp` uses the
  OS's ICU; on a device use its time-zone API). The shim's built-in table is only a fallback. Escargot built
  without ICU needs `patches/escargot/apply-noicu-localtime.mjs` or it reports UTC.
- Needs `WeakMap`, `Proxy`, `Symbol.toStringTag`, method shorthand, and ideally a second realm
  (`__host_new_realm`) for the iframe window; direct `eval` must see enclosing locals.
- The att/log request must carry the same User-Agent as the page fetch and as `navigator.userAgent`.

## 6. Pitfalls

- Source files are a mix of CRLF and LF. Scripted search-and-replace with `\n` in the pattern silently misses;
  use the Edit tool or normalise line endings in the script.
- Wrapping global `eval` breaks the VM (it relies on direct eval reaching its locals).
- A non-native wrapper on a built-in prototype method is detected; register it with `__bt_native`.
- In real Chrome, injected scripts need Trusted Types and the page's CSP nonce; the oracle disables page scripts
  during load instead.
- jsdom as the environment graded worse (71 bytes) than the hand-written shim; it is not a shortcut.

## 7. After fixing

Add a dated section to `report/notes-acceptance.md` (what changed, evidence, raw result file), update the live
rows in `report/windows-comparison.md`, keep every run including failures in `results/<date>/`, and update
sections 1, 2 and 4 of this skill if the recipe, threshold or list of checks changed.
