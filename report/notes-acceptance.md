# Acceptance notes (live, logged out) — 2026-12-06 / 2026-12-07

Scope: what `harness/ref/accept.mjs` does now, what each Innertube client returned, and what was and was not
demonstrated about PO tokens. Every statement is tagged **[live]** (observed in a request made from this machine),
**[browser]** (observed in a logged-out desktop browser session used only as a control) or **[yt-dlp]** (read from
yt-dlp master `_base.py` / `_video.py` fetched 2026-12-06, not verified).

Test videos: `dQw4w9WgXcQ` (default `--video`) and `aqz-KE-bpKQ` (default `--pot-video`). Player `05692067`
(a second player id `4478f82b` appeared in some sessions during the day).

## 1. Short version

- **TV works logged out.** The earlier `UNPLAYABLE "The page needs to be reloaded."` was caused by the signature
  timestamp: TVHTML5 7.x must be sent the 8-digit STS of the `tcl` player build (`player_ias_tcl.vflset/en_US/base.js`,
  sts `20788001`), not the 5-digit one from `tv-player-ias.js` (`20788`). yt-dlp does exactly this (`FORCE_STS_V8`).
  With that, `tv`, `tv_downgraded`, `tv_samsung` and `tv_simply` all return playable responses, no DRM. [live]
- **sig and n are proven**: 6 MiB served with the solved values, HTTP 403 with the untransformed `n`, HTTP 403 with
  the untransformed signature — Node reference and `bt-quickjs-ng-x86.exe`. [live]
- **PO token accepted / rejected is demonstrated on the subtitle (timedtext) endpoint, not on the media servers.**
  With the engine-minted video-bound token the WEB caption URL returns 7109 bytes; with no token, a one-character
  corruption, a random token or a token bound to another id it returns HTTP 200 with an empty body. Node reference
  and `bt-quickjs-ng-x86.exe`. [live]
- **The media servers (GVS) do not accept our tokens.** On SABR for an enforced video the StreamProtectionStatus is
  `ATTESTATION_PENDING` then `ATTESTATION_REQUIRED` with our token, exactly as with no token. A token captured from a
  real browser gets `OK` through the *same* Node SABR probe, so the probe is right and the tokens are the problem.
  See section 4 — this is the main open item.
- The `pot` URL parameter is **not enforced on any plain-HTTPS format URL** we could obtain (all clients below).

## 2. What each client returns today (logged out, `dQw4w9WgXcQ`) [live]

| client (`--client`) | bootstrap page | player JS / sts | player response | formats with URL | SABR url | notes |
|---|---|---|---|---|---|---|
| `tv` (TVHTML5 7.20261202.16.00) | `/tv` (Cobalt UA) | `tcl` / 20788001 | OK | only itag 18 (`signatureCipher`) of 27 | yes | full page `INNERTUBE_CONTEXT` sent, `configInfo.appInstallData` removed (yt-dlp #12563). No `drmFamilies` on any format. |
| `tv_downgraded` (TVHTML5 5.20260707) | `/tv` | `tcl` / 20788001 | OK | **all 27** (`signatureCipher`) | no | best TV variant: every adaptive format over plain HTTPS |
| `tv_samsung` (TVHTML5 5.20260707, Tizen UA) | `/tv` | see note | OK | all 27 (`signatureCipher`) | no | yt-dlp's logged-out default. Probed once with sts 20788001; not run through accept.mjs end to end |
| `tv_simply` (TVHTML5_SIMPLY 1.0) | watch page | `tcl` / 20788001 | OK | all 27 (`signatureCipher`); for `aqz-KE-bpKQ` 37 of 37 as plain `url` | yes | |
| `web_embedded` | `/embed/ID` (Referer set) | `tcl` / 20788001 | OK | only itag 18 (`signatureCipher`) | yes | also `hlsManifestUrl`; `encryptedHostFlags` + `thirdParty.embedUrl` sent |
| `android_vr` 1.65.10 | watch page (visitor data only) | none | OK | all 27 plain `url`, no `n`, pre-signed | yes | nothing for the JS engine to do |
| `visionos` 1.02 | watch page | none | OK | all 27 plain `url`, no `n` | yes | also `hlsManifestUrl` (probed once, not in accept.mjs) |
| `mweb` | watch page | `main` / 20788 | OK | only itag 18 (`signatureCipher`) of 30 | yes | unchanged from before |
| `web` | watch page | `main` / 20788 | OK | none | yes | SABR only |

Not established: whether `tv` would return DRM formats in other sessions (the yt-dlp wiki says "all formats DRM'd if
cookies aren't passed"; our requests carry the guest cookies set by `/tv` and saw no DRM in about ten sessions).

`visitorData` being ~556–572 characters is genuine. It is base64 of a ~415-byte protobuf with fields 1 (the 11-char
visitor id), 5 (timestamp), 6, 9, 12; the bulk is a rollout blob. The old regex and the ytcfg parse give the same value.

### Plain-HTTPS GVS results [live]

| run | format | solved n+sig (+pot) | no pot | untransformed n | untransformed sig | corrupted / random pot |
|---|---|---|---|---|---|---|
| `tv`, node | 18 | 206, 6 MiB | 206, 6 MiB | 403 | 403 | 206 / 206 |
| `tv`, bt-quickjs-ng-x86 | 18 | 206, 6 MiB | 206, 6 MiB | 403 | 403 | 206 / 206 |
| `tv_downgraded`, node | 136 (adaptive 720p) | 206, 6 MiB | 206, 6 MiB | 403 | 403 | 206 / 206 |
| `tv_simply`, node, dQw | 136 | 206, 6 MiB | 206, 6 MiB | 403 | 403 | 206 / 206 |
| `tv_simply`, node, aqz | 298 (plain url) | 206, 6 MiB | 206, 6 MiB | 403 | n/a | 206 / 206 |
| `android_vr`, node | 136 | 206, 6 MiB | 206, 6 MiB | n/a | n/a | 206 / 206 |

yt-dlp's tables say GVS requires a PO token for `tv_simply` / `mweb` https formats [yt-dlp]; that was **not** observed
for the first 6 MiB of any format here [live]. Enforcement may be later in the stream, per IP, or per video; only the
first 6 MiB of two videos were tried.

## 3. PO token: what is demonstrated

### 3.1 Subtitles — accepted and rejected [live]

Caption URLs in the WEB watch page's own player response carry `exp=xpe`. The player appends `potc=1&pot=<token>`
(player source: `a.includes("xpv")||a.includes("xpe")`). For `aqz-KE-bpKQ`, `fmt=json3`:

| request | result |
|---|---|
| no `pot` | 200, 0 bytes |
| token minted by the engine, bound to the video id | 200, 7109 bytes |
| same token with one character changed | 200, 0 bytes |
| random 87-byte token | 200, 0 bytes |
| engine token bound to a different id | 200, 0 bytes |

Same outcome with the Node reference and with `bt-quickjs-ng-x86.exe`, and earlier by hand for `dQw4w9WgXcQ`
(8079 bytes). So Google's servers verify the token cryptographically and check its binding, and the bare-engine
BotGuard run produces a token that passes that check. Caveats: this is `www.youtube.com/api/timedtext`, not a media
server. Caption URLs from an Innertube `player` call made with yt-dlp's older WEB `clientVersion` have no `exp=xpe`
and are served without a token — accept.mjs therefore takes the track from the page's `ytInitialPlayerResponse`.

### 3.2 SABR — enforcement seen, our token not accepted [live]

`harness/ref/sabr.mjs` sends `VideoPlaybackAbrRequest` protobufs (audio itag 140 + lowest avc1 video) to the WEB
`serverAbrStreamingUrl` (with the solved `n`), parses UMP parts, and follows the playhead for a few requests.

- Enforcement is **per video**. `dQw4w9WgXcQ`: `StreamProtectionStatus` = 1 (OK) with no token for 140+ s of media.
  `aqz-KE-bpKQ` and `jNQXAC9IVRw`: 2 (ATTESTATION_PENDING) from the first request.
- `aqz-KE-bpKQ`, no token: status 2,2,2,2 with 1.49 MB of media (~62 s), then status 3 (ATTESTATION_REQUIRED) with
  0 media bytes and a 2 s backoff. Reproducible, byte-identical across runs.
- Engine token (video-bound, visitor-data-bound, visitor-id-bound, protobuf-wrapped video id; in the body and/or as
  `pot=` query): identical to no token.
- Audio-only requests never reach status 3 within 8 requests (stay at 2 with 74-byte responses), so the probe
  requests audio+video.

### 3.3 Control with a real browser token [browser + live]

To separate "probe is wrong" from "token is not good enough", a logged-out desktop browser session played
`aqz-KE-bpKQ` and the `po_token` bytes of its own SABR requests were read (85 bytes, starts `32 53`).

- Replayed through `sabr.mjs` on a Node guest session (different visitor, same video): **status 1 (OK)** on the first
  request, on two separate Node sessions. With one bit flipped: status 2. So the probe, field numbers and binding
  (plain video id) are right, and GVS does validate the token.
- Tokens minted **inside that same browser** with the BgUtils recipe (jnn `Create` challenge + jnn `GenerateIT`, or
  `att/get` challenge + jnn `GenerateIT`): status 2 → rejected. So a real browser environment alone is not enough;
  the minting recipe matters.

## 4. Why our tokens fail on GVS — how far this got

What the current WEB app actually does [browser], captured by wrapping the BotGuard VM entry in an iframe load:

1. Challenge = the attestation challenge embedded in the page (`window.ytAtN({'R': <GetAttestationChallenge
   response>})`): `bgChallenge.{program, globalName, interpreterUrl}` plus a `challenge` string `a=6&a2=10&b=…`.
2. `vm.a(program, cb, true, undefined, fn, [[], []], "", false, [fn, fn, fn, fn], undefined)`.
3. Snapshot args: `[{e: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", c: <challenge string>}, undefined, webPoSignalOutput, undefined]`
   (response ~2000 chars).
4. Integrity token from **Innertube `POST /youtubei/v1/att/log`** with
   `{context, challenge, engagementType: "ENGAGEMENT_TYPE_INTEGRITY_GENERATION", webResponse, returnIntegrityToken: true}`
   → `{integrityToken: {integrityToken (80 chars / 60 bytes), estimatedTtlSecs: 43200, mintRefreshThreshold: 100}}`.
   No request to jnn `GenerateIT` is made on that path.
5. `webPoSignalOutput[0](integrityTokenBytes)` → minter → `minter(utf8(videoId))` → 85-byte token. The player uses
   this shared minter (`html5_use_shared_owl_instance=true`).

The BgUtils recipe that `driver.js` and the native harness implement differs in steps 1, 3 and 4 (jnn `Create`,
snapshot content binding `undefined`, jnn `GenerateIT`).

Reproduced in the Node reference (bare V8 + our DOM shim) — `mintViaAttLog()` in accept.mjs, step `attlog_mint`:

- The flow runs: snapshot is a normal `$…` response and `att/log` returns an integrity token. [live]
- But the snapshot is ~3150 chars (browser: ~2000), the integrity token is 84–96 chars (browser: 80) and the minted
  token is 96 bytes (browser: 85). GVS answers status 2 → **rejected** (`sabr_pot_attlog_flow`). [live]
- The same size pattern shows on the jnn path: integrity token 84 chars from bare V8, 88 from jsdom, 80 in a browser.
- `att/log` returned no integrity token in roughly one attempt in three (snapshot ~900 chars when taken too early, or
  on a second use of the same page challenge). A 400 ms wait after VM init was added; it is still not reliable.
- jsdom (BgUtils' own environment) cannot run the page challenge at all: the snapshot is an error string
  (`c.document.addEventListener(...).addEventListener is not a function`).

Reading of the evidence (inference, not proven): the integrity token carries the attestation verdict; a bare engine
with a DOM shim gets a token that is cryptographically valid (timedtext accepts it) but is marked differently from a
browser's, and the media servers refuse it. Not yet shown: that the `att/log` recipe run *in a real browser by our
own code* yields an accepted token (the page's own run of it does). That would be the next experiment, followed by
diffing the bare-V8 snapshot against the browser's (the ~1150 extra characters are probably error/absence reports
from the shim).

Consequence for the engine evaluation: "integrity token issued" is not a sufficient pass criterion for BotGuard.
The criterion that matters for media is `StreamProtectionStatus == 1` on an enforced video.

## 5. Changes in `harness/ref/`

`accept.mjs` (CLI and JSON-lines output kept; fields only added):

- Clients: `tv` fixed (tcl player, 8-digit sts, page `INNERTUBE_CONTEXT`); added `tv_downgraded`, `tv_samsung`,
  `web_embedded`, `android_vr`; `tv_simply` uses the tcl player.
- New options: `--itag N`, `--pot-video ID` (default `aqz-KE-bpKQ`), `--sabr-client web|same|none` (default `web`).
- New steps: `pot_player_response`, `attlog_mint` (node only), `gvs_untransformed_sig`, `subs_*`, `sabr_*`.
- New result fields: `sigRequiredObserved`, `subs{…}`, `sabr{…}`, `potAcceptedBy{timedtext, gvsSabr, gvsSabrAttLogFlow}`,
  `potAcceptedObserved`, `potRejectedObserved`, `potEnforcedVia`. `potRequiredObserved` / `potValidatedObserved` keep
  their old meaning (plain-HTTPS `pot` parameter only).
- The engine is asked for several bindings in one run: `bg --live --bind <videoId>,<visitorData>,<potVideoId>,… --tokens <file>`
  (the native exe already accepts a comma-separated list). n/sig are solved once per player-JS file.
- The BotGuard stage is retried once with a fresh challenge ("integrity token refused" happened once in ~15 runs).
- `--out` now also accepts an absolute path.

`sabr.mjs` (new): minimal protobuf encoder/decoder, UMP framing, `sabrProbe()`.

Request volume per default run: 2 pages, 2–3 player JS (cached in `build/work`), 2 player calls, ~4 attestation
calls, ~22 GVS range requests (≤ 6 MiB per pull), 5 timedtext, ~15 SABR requests (≤ 1.5 MB each probe).

## 6. Driver / native changes needed (not made — `harness/js`, `harness/native` untouched)

To let a native harness run the WEB app's integrity flow (section 4):

1. `driver.js` `bg_init`: pass `""` as argument 7 and four callbacks (cosmetic; matches the page).
2. `driver.js` `bg_snapshot(contentBindingJson)`: pass `JSON.parse(contentBindingJson)` as the first snapshot
   argument instead of `undefined`.
3. Challenge file: accept `{globalName, program}` taken from the page's `ytAtN` data (already the same shape), and
   keep the `challenge` string alongside it.
4. Native `bg --live`: add a mode that posts the snapshot to `/youtubei/v1/att/log` (JSON body above, with the page's
   `INNERTUBE_CONTEXT`, cookies and `X-Goog-Visitor-Id`) and reads `integrityToken.integrityToken`, instead of jnn
   `GenerateIT`. Simplest split: let accept.mjs do the HTTP call and give the exe two sub-steps, "snapshot to file"
   and "mint from integrity-token file" — which needs the runtime to stay alive between them, or a stdin protocol.
5. Observation worth a look in `dom.js`: a snapshot taken immediately after `bg_init` is sometimes a short one.

`accept.mjs` carries its own copy of this glue (`ATT_GLUE`) for `--exe node` only.

## 7. Reproduce

From `C:\proj\BoxTube`:

```
tools\node\node.exe harness/ref/accept.mjs --exe node --client tv
tools\node\node.exe harness/ref/accept.mjs --exe build\harness\bt-quickjs-ng-x86.exe --client tv
tools\node\node.exe harness/ref/accept.mjs --exe node --client tv_downgraded --sabr-client none
tools\node\node.exe harness/ref/accept.mjs --exe node --client tv_simply --video aqz-KE-bpKQ
tools\node\node.exe harness/ref/accept.mjs --exe node --client mweb
tools\node\node.exe harness/ref/accept.mjs --exe node --client android_vr
```

Results append to `results/acceptance.jsonl`. Look at `subs_*` for token accepted/rejected, `sabr_*` for the media
server's verdict, `gvs_*` for sig/n.

The browser control in 3.3 / 4 is not scripted: it needs a logged-out desktop browser, a hook on `fetch` to read
field 19.2 of the SABR request body, and that token passed to `sabrProbe()` as `poToken`.

## 8. Addenda (late findings)

- **Token quality varies between runs of the same engine.** [live] In one of four Node-reference runs the engine
  token was 124 base64 chars instead of the usual 116 (integrity token longer by a few bytes) and timedtext
  **rejected** it (`subs_pot` 0 bytes, `potAcceptedBy.timedtext: false`, results line `client: mweb`,
  2026-12-07); the immediate rerun gave a 116-char token that was accepted. So "integrity token issued" has at
  least three grades as seen from outside: accepted by GVS (browser only so far), accepted by timedtext only
  (usual bare-engine result), accepted by neither (occasional). `steps.engine.potBindings` records the token length
  per binding; compare it when a run disagrees.
- accept.mjs retries the BotGuard stage once with a fresh challenge when the attestation is refused outright (no
  integrity token) — for `--exe node` and for native exes. It does **not** retry on a merely degraded token, so that
  the degraded case stays visible in the results.
- Per-engine runs (same command, only `--exe` changes; x64 and x86 binaries both work as they are separate processes):

```
for %e in (quickjs-ng-x86 escargot-x86 escargot-munmap-x86 jsc-jit-x64 jsc-nojit-x64) do tools\node\node.exe harness/ref/accept.mjs --exe build\harness\bt-%e.exe --client tv
```

  Only `bt-quickjs-ng-x86.exe` was actually run through the final script (TV: 6 MiB with n+sig, 403/403 on the
  untransformed controls, subtitles accepted/rejected, SABR not accepted). The other binaries were not run by me.
  Each run needs the exe to support `solve <player> <challenges> <out>` and
  `bg <dir> --live --bind a,b,c --tokens <file>`; visitor-data bindings contain `%` characters on the command line.

## 9. PO token accepted by the media servers — gap closed (2026-12-08) [live]

Records: `results/2026-12-08/acceptance-engines.jsonl` (every run of the day, failures included), table in
`results/2026-12-08/acceptance-engines-summary.md`. Sections 3.2, 4 and 6 above describe the state before this.

### 9.1 Result

Same SABR probe as section 3.2, WEB guest session, video `aqz-KE-bpKQ` (enforced), token minted by the engine
harness itself (`bt-<engine>.exe att`, which also makes the `att/log` call natively):

| engine (Windows build) | integrity token | `StreamProtectionStatus` with our token | without / random / corrupted token |
| --- | --- | --- | --- |
| QuickJS-NG v0.18.0 i686, unpatched | 64 bytes | **OK, OK** | pending → required |
| QuickJS-NG x64 | 64 | **OK, OK** | pending → required |
| Escargot i686 (+ local-time patch, 9.4) | 64 | **OK, OK** | pending → required |
| Escargot x64 | 64 | **OK, OK** | pending → required |
| JavaScriptCore i686 C-loop | 64 | **OK, OK** | pending → required |
| JavaScriptCore x64 JIT (slim) | 64 | **OK, OK** | pending → required |
| Node reference (V8) | 64 | **OK, OK** | pending → required |

Cost on QuickJS-NG i686 for the whole attestation: about 350 ms for the program run, 2 ms per mint, 6 MiB peak
private memory.

### 9.2 What it took

1. The current WEB recipe (page challenge from `ytAtN`, snapshot requested inside the setup callback, Innertube
   `att/log`, same User-Agent for page and `att/log`, `yt.config_.EVENT_ID` and `document.URL` of the watch page).
2. A grade oracle. The decoded length of the integrity token is the server's verdict on the snapshot: 60 bytes for
   a clean Chrome, +2 per failed check (+3 for a few), at most three checks shown. Media servers honoured tokens
   minted from 60–64 bytes and refused 66 and up, for real Chrome (degraded on purpose) and for our engines alike.
3. A local Chrome driven over a debugging pipe (`harness/ref/chrome-oracle.mjs`) to find, one property at a time,
   what real Chrome may lose without losing grade, and an operation trace of the BotGuard VM
   (`--optrace`, `harness/ref/optrace-node.mjs`) to see what the program actually reads.
4. Shim fixes that mattered (`harness/js/dom.js`): the page presented as a hidden background tab (a "visible" page
   gets frame-timing probes a timer-driven host fails); `a.click()` dispatching to `onclick`; `matchMedia` answers;
   `window.chrome`; branded accessors that throw `Illegal invocation` off-object and print as native code;
   iframe `contentWindow` as a second realm; `document.URL` agreeing with `location`.
5. For non-V8 engines one more thing: **`Date.prototype.toString()` must end in the zone's English long name**
   ("... GMT+0200 (Eastern European Standard Time)"), consistent with the offset. QuickJS-NG prints no name,
   Escargot printed the Windows name with a zero offset; either costs one check, which is the difference between
   64 (accepted) and 66 (refused). The host now supplies the names (`__BT_TZNAME`, from the OS's ICU on Windows;
   a device would use its own time-zone API) and the shim appends them.

Not needed, although the program does look: the wording of engine error messages. It evaluates seven snippets
(`harness/js/experiments/errs.js`) and records the messages; QuickJS-NG, Escargot and JavaScriptCore each word them
differently from V8 and pass anyway. A QuickJS-NG build patched to V8's wording graded no better, so the patch was
dropped. Reversing the property order of built-in prototypes in the iframe realm did not change the grade either.

### 9.3 Things a client has to handle

- **The grade is fixed per page challenge.** Roughly one challenge in five grades 66–68 on every engine including
  V8 (three attempts on one challenge: 68, 68, 68; next challenges: 64, 64). Attesting again on the same challenge
  does not help; fetch the watch page again and use its challenge. The client can see the grade itself (integrity
  token length), so the rule is: more than 64 bytes → new challenge. `accept.mjs` does this (up to four) and
  records each attempt in `attemptBytes`.
- A token minted from a refetched page (whose visitor data differed from the session's) was still honoured on the
  original session's SABR URL [live, three runs]. Not explored further.
- About one run in six returns no integrity token at all; same remedy.
- Two failed checks remain in every 64-byte run and are not identified. Three is refused, so the margin is zero
  checks. Any regression in the shim, or a new check on Google's side, shows up as 66 and pending playback.

### 9.4 Engine patches

- Escargot without ICU treats local time as UTC (zone offset hard-coded to 0 in `DateObject.cpp`).
  `patches/escargot/apply-noicu-localtime.mjs` gives the non-ICU build offsets from the C runtime. An ICU build
  would not need it.
- QuickJS-NG and JavaScriptCore: none.

### 9.5 Not done

- TVHTML5 has not been through this flow (WEB only). Linux/ARM32 not started.
- The time-zone table in the shim is a fallback for a dozen common zones; hosts should pass the real names.
- QuickJS-NG's Windows build reports the same UTC offset for January and July; summer-time names are untested.

## 10. TVHTML5: PO token accepted by the media servers (2026-12-08) [live]

Records: `results/2026-12-08/acceptance-tv.jsonl` (all runs, including the failed ones before the retry rule).
Command: `node harness/ref/accept.mjs --exe <harness|node> --client tv --video aqz-KE-bpKQ --sabr-client same`.

TV differs from WEB in three ways.

1. **Binding.** The TV media servers want the token bound to the session's **visitor data**, not to the video id.
   Visitor-bound token: `StreamProtectionStatus` OK on 7 of 7 SABR requests. Video-bound token from the same
   minter, no token, a random token, and the visitor-bound token with one byte flipped: pending on every request.
2. **Recipe.** The plain recipe is enough: challenge from `jnn/v1/Create`, snapshot, `jnn/v1/GenerateIT`, mint
   (the harness's `bg --live` scenario). The `/tv` page embeds no challenge (`ytAtN` absent); Innertube
   `att/get` with the TV context does return one, but the `att/log` flow was not needed and not tried on TV.
   The same plain-recipe token is not honoured for WEB (section 9), which needs the page-challenge flow.
3. **Enforcement is softer.** Without a token the status stayed "pending" for all seven requests (about 59 s of
   media, 1.47 MB) and never became "required"; media kept flowing. How long the server tolerates "pending" on TV
   was not measured.

| engine (Windows build) | video-bound token chars (attempts) | visitor-bound token | corrupted visitor-bound | no token |
| --- | --- | --- | --- | --- |
| QuickJS-NG i686 | 116 | **OK ×7** | pending | pending |
| QuickJS-NG x64 | 116 | **OK ×7** | pending | pending |
| Escargot i686 | 116 | **OK ×7** | pending | pending |
| Escargot x64 | 116 | **OK ×7** | pending | pending |
| JavaScriptCore i686 C-loop | 116 | **OK ×7** | pending | pending |
| JavaScriptCore x64 slim JIT | 116 | **OK ×7** | pending | pending |
| Node reference | 116 | **OK ×7** | pending | pending |

The grade rule of section 9.3 applies here too. Before the retry rule one QuickJS-NG x64 run produced a longer
token (video-bound 124 characters instead of 116) and its visitor-bound token got "pending"; one Escargot run was
refused an integrity token twice in a row. `accept.mjs` now asks for a fresh challenge (up to four) until the
video-bound token is at most 120 characters and records the attempts in `potAttemptChars`. A 116-character token
corresponds to a better grade than the WEB flow reaches (120), so the plain recipe has more margin on TV.

Not covered: the `att/get` + `att/log` flow on TV; what `LIVING_ROOM_PO_TOKEN_ID` in the `/tv` page config is
for; behaviour past one minute of "pending"; whether the tv client's plain-HTTPS itag 18 URL will start enforcing
`pot` (today it does not: any token or none gives 206).

## Addendum 2026-12-08: timing of the first media request [live]

A correctly solved format URL was answered 403 when requested less than about 3 s after the Innertube player response, and 206 when the same URL was requested later (0 of 7 accepted at 0.6-2.5 s, 5 of 9 at 3.0-3.2 s, 12 of 12 at 4-10 s; retry of a refused URL 3 s later: 2 of 2). Earlier runs in this file never hit it because solving took about 10 s. Details and rows: `report/notes-player-slicing.md`, "A format URL is refused during the first seconds"; `accept.mjs --gvs-delay MS --gvs-retry MS`.

## 11. The two failed checks on the WEB token: interface lists and the Chrome version (2026-12-10) [live]

The WEB integrity token sat at 64 bytes (clean Chrome: 60; refused from 66), with two failed checks unidentified.
Both are now identified and fixed in the shim. Grades after the fix: 60–63 bytes on ordinary challenges, the same on
every engine.

**What the program does.** Per challenge it lists the own property names of the iframe window, picks about ten
constructors at random plus a few fixed ones (`SpeechSynthesis`, `SpeechSynthesisEvent`, `HTMLVideoElement`,
`Notification` or `WebGL2RenderingContext`), and for each calls `Object.getOwnPropertyNames(X.prototype)` and
reduces the list to four numbers (op trace: `optrace-node.mjs`, `chrome-oracle.mjs --optrace`). Our iframe window
had about sixty constructors where Chrome has 962, so most picks hit nothing.

**What the service compares with.** The lists are judged against the Chrome version in the User-Agent. With every
Chrome 158 interface present but a User-Agent claiming Chrome 131, grades stayed mixed (60–64, mostly 63). With the
User-Agent of the same Chrome 158 the lists came from, the same challenges went from 64 to 60 or 61.

**Evidence** (same page challenge graded with several shim variants, `harness/ref/att-ab.mjs`; the grade of one
challenge is repeatable, so this removes the per-challenge noise):

| Variant (User-Agent Chrome 158) | Grades on the same challenges |
|---|---|
| shim as before | 64, 68, 64, 64, 68, 64, 64, 64 |
| every Chrome 158 interface present | 60, 61, 61, 60, 64, 60, 61, 60 |
| real Chrome 158 headless, untouched / iframe window cut down to the shim's interfaces | 62, 62 / 63, 65, 65 |

Things tried that changed nothing: a `Notification` interface with `permissions.query()` answering "prompt"
(`experiments/h-notification.js`); reordering the second realm's built-in prototypes.

**The fix** (`harness/js/dom.js`, block "interface surface of a real Chrome"; data `harness/js/dom-ifaces.js`,
176 KB, generated by `harness/ref/gen-dom-ifaces.mjs` from a dump of real Chrome,
`experiments/oracle/dump-interfaces.js`):

- The iframe window and the top window expose all 962 constructors. The ~880 the shim does not implement are
  entries that build the interface on first read from one line of text (constructor that throws, members that throw
  `Illegal invocation` on the prototype and do nothing on an instance, constants with Chrome's values).
- Interfaces the shim implements keep their behaviour and get Chrome's property names in Chrome's order. Names that
  only jsdom's surface had (`ontouchstart`, `audioTracks`, ...) are dropped; names Chrome keeps on a parent
  interface move there.
- The User-Agent is now the one stored with the interface data (Chrome 158), in the shim, the page fetch and the
  att/log request. **The two must be regenerated together** when moving to a newer Chrome.

Offline, 954 of 962 interfaces match Chrome exactly in names, order, statics, tag and constructor; the differences left
are two names the shim keeps on the prototype where Chrome has them on the instance (`Event.isTrusted`,
`Document.location`).

**Results with the final shim.**

| Check | Result |
|---|---|
| Same 4 challenges on V8, QuickJS-NG x86/x64, Escargot x86/x64, JSC cloop x86, JSC JIT x64 | identical on all seven: 60, 61, 61, 66 |
| Same 8 challenges, V8 vs QuickJS-NG x86 | identical: 60, 60, 62, 60, 61, 63, 61, 60 |
| Separate challenges, V8 / QuickJS-NG x86 | 60, 61, 63, 60, 61, 61 / 63, 61, 63, 61, 64, 64 |
| SABR probe, QuickJS-NG x86, WEB (`accept.mjs`, token from a 61-byte grade) | OK, OK; no token / corrupted / random: pending → required |
| SABR probe, QuickJS-NG x86, TV (visitor-bound token) | OK ×7; corrupted: pending |

Cost on QuickJS-NG i686, one run before and after: boot 16 → 24 ms, challenge init 348 → 366 ms, peak private
memory 6.2 → 8.1 MB. The data file is 176 KB of text; only the interfaces a challenge picks are built.

**What is still open.** Grades are 60–63 rather than always 60, so on some challenges one more small difference is
seen (one or two bytes); I did not find it. Some challenges still grade 64 with or without the interfaces, and a few
grade 65–66 or return no token, as before; the rule "more than 64 bytes → take a fresh challenge"
stays. One day, one IP, one video, logged out.

Raw grades: `results/2026-12-10/iface-ab.jsonl`, `iface-engines.jsonl`, `acceptance-engines.jsonl`.

## 12. The remaining bytes and the missing tokens: aliases and value types; Chrome 159 (2026-12-10) [live]

After §11 two things were open: some challenges graded 61–66 instead of 60, and some returned no token. Both are
explained and fixed in the shim, and the shim was moved to Chrome 159, which was installed today.

**Result.** Fresh challenges in the V8 reference, logged out, one video:

| Shim | Challenges | 60 | 61 | 63–66 | no token |
|---|---|---|---|---|---|
| §11 state, Chrome 158 data | 60 graded | 28 | 25 | 7 | (some; two samplers ran at once, not counted) |
| + aliases, Chrome 159 data | 20 | 14 | 4 | 0 | 2 |
| + value types | 20 | 18 | 1 | 0 | 1 |
| + arrays told from list objects | 44 | 43 | 0 | 1 (a 65) | 0 |

Real Chrome 159 (headful): 60 on 8 of 8 challenges, and 60 on 9 of 9 with WebGL removed, the navigator extras
removed, or both. So every grade above 60 was the shim's doing, not the challenge's, except possibly the single 65.

**Chrome update.** 158 → 159 changed 16 interfaces, added 4 (WebTransportDatagramsWritable, WebTransportReceiveStream,
WebTransportSendGroup, WebTransportSendStream) and removed 1 (ProtectedAudience). The shim with 158 data and a 158
User-Agent graded the same as with 159 data and a 159 User-Agent (159: 60, 60, 61, 63, 61, 61, 60, 61, 61 and one
missing token, before the fixes below). The update made no measurable difference; both versions are accepted today.
The shim now carries 159 data and a 159 User-Agent everywhere.

**What is judged per interface.** Per challenge the program samples ten interfaces from the iframe window plus four
constant ones. Only the first of the ten is picked with Math.random; the other nine are fixed by the challenge and
judged. On one challenge (base 61): disturbing the name order of any of the nine gave 64 (WebGL2RenderingContext,
sampled twice: 66); disturbing the random one or the four constant ones changed nothing; two disturbed still gave 64,
so it is one flag. Moving or dropping a name costs the flag; an extra name at the end, the constructor's length, name
or statics, enumerability, toStringTag, the prototype chain and the top window did not.

**63/64: aliases.** In every 63/64 trace one judged slot had no getOwnPropertyNames call: the program asked for a
name the shim's window did not have. The capture had skipped constructors under a second name. Chrome has 11
(webkitURL, webkitRTCPeerConnection, webkitMediaStream, WebKitMutationObserver, WebKitCSSMatrix, FeaturePolicy and
five webkitSpeech names); they are now the same function under both names.

**No token and 61: value types.** About one challenge in twelve (2 of 24 saved, then 1 of 40 more) made the program
stop early in the shim; this repeats offline and the same challenges run to the end in real Chrome. Tracing register
writes of the same challenge in both showed why: the program evals a few expressions per challenge (an `<img>`, a
`<div>`'s style, a mouse event, window, screen, history), reads one property of each, takes its type (typeof, with
"null" for null and "array" for an Array) and folds the answers into the key that decrypts its own bytecode. One
wrong type and the bytecode decodes wrongly. Found cases: `document.createElement('img').attributes` was null in the
shim (an object in Chrome); `childNodes` was an Array (a NodeList in Chrome). The same answers also reach the
server: with the types right, the 61 grades disappeared.

The capture now records the type of every accessor's value on fresh instances (1,336 members of 164 interfaces), the
top window's 1,246 own names with types and the 750 own names of an element's style. The shim answers unimplemented
members with a value of Chrome's type, gives the window and the style Chrome's names, and hands out list objects
where Chrome has NodeList, HTMLCollection, PluginArray or MimeTypeArray.

**Checks.**

| Check | Result |
|---|---|
| `type-check.mjs`: type of every property of 17 expressions, shim against Chrome 159 | 5,814 of 5,822 the same (366 wrong before); the 8 left are neighbours of body/html (object in Chrome, null in the shim) and `document.passive_signin` |
| `att-offline.mjs`: saved challenges that run to the end, with and without a second realm | 64 of 64 (22 of 24 before) |
| Same challenge on V8, QuickJS-NG x86/x64, Escargot x86/x64, JSC cloop x86 | 6 challenges, all 60 on all six |
| Same challenge on V8 and JSC JIT x64 | 4 challenges, all 60 |
| Media servers, WEB token from QuickJS-NG x86 (grade 60) | OK; no token, random and corrupted tokens were not |
| Media servers, TV token from QuickJS-NG x86 | OK; the controls were not |

Cost on QuickJS-NG i686 in the accepted WEB run: challenge init 360 ms, peak 7.9 MiB (366 ms and 7.9 MiB in the
same probe before the change). `dom-ifaces.js` grew from 176 KB to 210 KB.

**Open.** One challenge in 44 graded 65, on V8 and on JavaScriptCore alike; cause unknown, and the challenge was not
kept. Eight property types still differ (above). The rule "more than 64 bytes or no token → take a fresh challenge"
stays as a safety net. One day, one IP, one video, logged out; live acceptance was probed on QuickJS-NG x86 only.

The first seven rows of `types-engines-ab.jsonl` show grade 0 for JSC JIT x64: the wrong DLL directory was on PATH
and the program never started. The last four rows are the valid ones.

Tools: `harness/ref/att-sample.mjs`, `att-perturb.mjs`, `att-offline.mjs`, `type-check.mjs`;
`chrome-oracle.mjs --replay/--regtrace/--pctrace`. Procedure: skill `yt-chrome-surface`.
Raw rows: `results/2026-12-10/iface-sample*.jsonl`, `iface-perturb.jsonl`, `chrome159-degrade.jsonl`,
`types-engines-ab.jsonl`, `acceptance-engines.jsonl`.

## 13. The last odd grades: a layout test, and built-ins on engines other than V8 (2026-12-10) [live]

Starting point: about one challenge in fifty graded 61 or 65 in the V8 reference, and the ARM build once graded 63
where V8 got 60. The challenges had not been kept. Two new instruments made them catchable:

- `harness/ref/att-pair.mjs`: real Chrome (headful, off-screen) and the shim attest the **same** page challenge in
  the **same** session (`chrome-oracle.mjs --save` hands over ytcfg, cookies and User-Agent). A challenge Chrome
  itself grades above 60 is the challenge's doing.
- `att-ab.mjs --keep dir`: challenges on which engines disagree are saved with their session for replays.

**Cause 1, grade 61 on every engine: a layout test.** Some challenges build a tree of nested `<span>`s (inline,
`margin:8px`, one "X" each), insert it before `document.body`'s first child and read `offsetLeft` of five of them
through `children`. Traced on one caught challenge (Chrome 60, shim 61 twice): Chrome answered 8, 75, 178, 105, 127;
the shim answered 0 five times, and built another tree, because `insertBefore` ignored its reference node and
`children` also listed text nodes. Fixed in `harness/js/dom.js`: `insertBefore` honours the reference node,
`children` holds elements only, and inline spans get Chrome's layout (measured with
`harness/js/experiments/oracle/measure-spans.js`: start after the left margin, "X" is 6.2708 px wide in the watch
page's 10px font, `offsetLeft`/`offsetWidth` rounded, `offsetTop` 0, `offsetHeight` 12, `clientWidth` 0). The
shim then gives the same five numbers on that challenge, and the challenge re-graded 60.
Offline check: `node harness/ref/layout-check.mjs` (116 values, 0 different).

**Cause 2, grade 63 on QuickJS-NG only: language built-ins.** The interfaces the program samples include language
built-ins (String, DataView, Uint8ClampedArray, Iterator, ...). It lists a sampled prototype's own property names
and uses the name at a challenge-fixed position, so the order has to be Chrome's. V8 has Chrome's order by itself,
which is why the V8 reference never showed it. QuickJS-NG differed on 18 prototypes (all typed arrays and Array:
order; Function, Error, ArrayBuffer, Iterator: extra names of its own; its built-in DOMException: order) and on the
static names of 8 constructors; Escargot differed on a similar set. On 24 fresh challenges QuickJS-NG graded 63 on
4 where V8 graded 60; the three kept ones sampled Uint8ClampedArray/RegExp/Iterator, Uint8ClampedArray/DataView and
String/DataView/DOMException. It is not specific to ARM. The earlier statement in the skill `yt-pot-debug` that
"property order of built-in prototypes" does not matter was wrong for sampled built-ins.
Fixed in `dom.js` (`ifAlignBuiltin`): engine-only names are removed, configurable members are re-defined in
Chrome's order, and where a non-configurable property is in the way (`BYTES_PER_ELEMENT`, `prototype`,
DOMException's constants) the order is recorded and `Object.getOwnPropertyNames` / `Reflect.ownKeys` answer with
it. On V8 nothing is recorded and the two functions stay untouched.
Offline check: `node harness/ref/iface-check.mjs --exe <harness>` now gives the same result as V8 (954 same, the 8
known differences) on QuickJS-NG x86/x64, Escargot x86 and the ARMv7 build.

| Check | Result |
|---|---|
| Pairs Chrome / shim (V8), before the layout fix | 48 of 50 at 60/60; one 61/61 (Chrome too); one 60/61 (the layout test) |
| The caught 60/61 challenge, re-graded with the fix | 60 |
| Pairs Chrome / shim (V8), after the layout fix | 60 of 60 at 60/60 |
| V8 vs QuickJS-NG x86, before the built-in fix | 20 of 24 equal; 4 with 60 vs 63 |
| Three kept 63 challenges on QuickJS-NG x86, re-graded with the fix | 60, 60, 60 (one of them five times: 60 each; previous shim five times: 63 each) |
| V8, QuickJS-NG x86, x64, Escargot x86, ARMv7 on shared challenges, all fixes | 20 of 20 at 60 on all five |
| Media servers, token minted by QuickJS-NG x86 and by the ARMv7 build | OK; no token and a corrupted token were not |

Cost on QuickJS-NG i686 (median of five runs on one challenge, previous shim → fixed): boot 35.9 → 38.8 ms,
challenge init 365 → 365 ms, peak private memory 7.7 → 8.1 MB.

**Still open.** The single 65 (V8 and JavaScriptCore, section 12) did not come back in 110 pairs and 60 engine rows
and stays unexplained. One challenge in 110 graded 61 in real Chrome too. The eight type differences of section 12
(children and siblings of `body`/`html`, `document.passive_signin`) are left: they reflect the watch page's own
content, and none of the traced challenges asked about them. JavaScriptCore was not re-run after these fixes. Two of
the four first kept challenges were deleted by a mistake in a shell loop before they were replayed. One day, one IP,
one video, logged out.

Raw rows: `results/2026-12-10/att-pair.jsonl`, `att-pair-fixed.jsonl`, `builtin-engines-ab.jsonl` (its first 30 rows were
transcribed from console output), `acceptance-engines.jsonl`, `acceptance-arm32.jsonl`.
