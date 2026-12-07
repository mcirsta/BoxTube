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
for %e in (quickjs-ng-x86 escargot-x86 escargot-munmap-x86 hermes-x86 jsc-jit-x64 jsc-nojit-x64) do tools\node\node.exe harness/ref/accept.mjs --exe build\harness\bt-%e.exe --client tv
```

  Only `bt-quickjs-ng-x86.exe` was actually run through the final script (TV: 6 MiB with n+sig, 403/403 on the
  untransformed controls, subtitles accepted/rejected, SABR not accepted). The other binaries were not run by me.
  Each run needs the exe to support `solve <player> <challenges> <out>` and
  `bg <dir> --live --bind a,b,c --tokens <file>`; visitor-data bindings contain `%` characters on the command line.
