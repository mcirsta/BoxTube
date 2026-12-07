---
name: yt-pot-debug
description: Re-investigate YouTube PO-token / BotGuard attestation for BoxTube when minted tokens stop being accepted by media servers (StreamProtectionStatus pending/required, SABR stalls, att/log changes, new challenge format). Covers the known recipe, the integrity-token grade oracle, the browser-vs-shim bisection method and the tools in harness/ref.
---

# YouTube PO-token debugging (BoxTube)

Use when YouTube changes something and PO tokens minted by our embedded engine are no longer accepted, or when
porting the flow to a new engine. Logged-out only, low request volume, no cookies/accounts beyond what the watch
page sets. Dated findings live in `report/notes-acceptance.md`; raw runs in `results/<date>/`.

## 1. Known recipe (verified 2026-12-08, WEB client)

1. Fetch the watch page with one fixed User-Agent. Parse `ytcfg.set({...})` (need `EVENT_ID`, `VISITOR_DATA`,
   `INNERTUBE_CONTEXT`, `INNERTUBE_CLIENT_VERSION`) and `window.ytAtN({'R': '...'})`, which holds
   `bgChallenge{program, globalName, interpreterUrl}` and the `challenge` string.
2. Load the interpreter, then
   `vm.a(program, setupCb, true, undefined, telemetryCb, [[],[]], "", false, [f2,f1,f1,f2], undefined)`.
3. In `setupCb(snapshotFn)` call
   `snapshotFn(cb, [{e:"ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c:challenge}, undefined, webPoSignalOutput, undefined])`.
4. `POST /youtubei/v1/att/log` with `{context, challenge, engagementType, webResponse: snapshot,
   returnIntegrityToken:true}`; same User-Agent as step 1; headers `X-Goog-EOM-Visitor-Id`,
   `X-Youtube-Client-Name/Version`.
5. `webPoSignalOutput[0](integrityTokenBytes)` gives the minter; `minter(utf8(videoId))` is the PO token.

Reference implementation: `harness/ref/att.mjs` (`GLUE`, `attMint`). Acceptance probe: `harness/ref/accept.mjs`
(`--ext-pot label=token` runs a SABR probe via `harness/ref/sabr.mjs`).

## 2. The grade oracle

The length of the integrity token returned by att/log tells how the server graded the snapshot:

- 80 chars = browser grade. Minted token is 85 bytes and the media servers answer `StreamProtectionStatus` 1 (OK).
- Every "problem" adds 4 chars (84, 88, 92, ...). Such tokens still mint, and timedtext accepts them, but the
  media servers answer status 2 (attestation pending) on enforced videos.
- 0 / no token = hard failure (e.g. `about:blank` location).

Always test on a video where enforcement is on (`aqz-KE-bpKQ` was; `dQw4w9WgXcQ` was not). A token-shaped string
proves nothing; only the SABR probe does.

Known penalties (one unit each): missing or foreign `yt.config_.EVENT_ID` (must come from the same page as the
challenge); `navigator.webdriver` true; att/log User-Agent different from the page-fetch User-Agent.

Shown NOT to matter in a real browser (grade stays 80): caller stack, timing, second run, missing `Image` /
`IntersectionObserver`, navigator props undefined, canvas `getContext` null, non-native wrappers on common DOM
functions, no `window.chrome`/plugins, zero element sizes. Check `report/notes-acceptance.md` for the current list.

## 3. Method when it breaks

Work from the outside in; stop at the first step that explains the failure.

1. **Is it the recipe or the environment?** Run our glue (the `GLUE` string) inside a real logged-out browser tab
   on the watch page. If the browser also gets more than 80 chars, the recipe changed: diff what the page itself
   does (search base.js for `att/log`, `ENGAGEMENT_TYPE_`, the `vm.a(` call arity, `ytAtN`). If the browser gets 80,
   the recipe is fine and our environment is graded down.
2. **Transport check.** Take a snapshot made in the browser and submit it from plain Node `fetch` with the same
   User-Agent. 80 means headers/transport are fine.
3. **Environment bisection, browser side.** Degrade the browser toward our shim one property at a time (write a
   stripped page variant into a same-origin iframe, run the glue, read the token length). Each +4 chars is one
   thing the server cares about.
4. **Environment bisection, Node side.** `node harness/ref/att.mjs --trace --logs` with `REF_PROBE=all`:
   - `--trace` uses the V8 inspector to list every exception thrown inside the BotGuard VM, with the generated
     function source and operands. A `reading 'apply'` error means a method the shim lacks; the argument list
     usually names it (e.g. `"audio/x-m4a"` was `canPlayType`).
   - `--logs` prints every property the program read from shim objects and every `MISSING` one.
   - `--extra file.js` loads an experiment after `dom.js` (see `harness/js/experiments/`).
   Fix one suspect, re-run, watch the token length. Run twice; an occasional run returns no token.
5. **Confirm on media servers** with `accept.mjs`, then port to `harness/js/driver.js` and re-run acceptance per
   engine (`results/<date>/acceptance-engines.jsonl`).

## 4. Pitfalls

- Chrome pages need Trusted Types (`trustedTypes.createPolicy`) and the page's CSP nonce for injected scripts.
- The interpreter must be loaded with a script element in the browser (cross-origin fetch fails).
- The full YouTube app inside an iframe eventually navigates the tab; use stripped pages and short polls.
- In-page helpers vanish on reload. Long awaits in a hidden pane time out; start async and poll.
- jsdom defaults `document.hidden=true`; the program polls `document.hidden` and must see a visible page.
- Patching `Function.prototype.toString` to fake native functions made the grade worse (92 to 100). Keep it off
  (`__BT_FAKE_NATIVE`) unless a test shows it helps.
- The program evals small snippets and records the engine's error messages, and samples random interface names
  from a fresh iframe window; both fingerprint the engine/browser version against the claimed User-Agent.
- Do not start background bridge servers to shuttle data between browser and Node without asking the user.
- Never send account cookies or personal data; logged-out sessions only.

## 5. After fixing

Update `report/notes-acceptance.md` (dated finding, evidence label, raw result file) and the acceptance rows in
`report/windows-comparison.md`; update sections 1 and 2 of this skill if the recipe or penalty list changed.
