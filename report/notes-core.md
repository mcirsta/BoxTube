# Core library (`core/`): TV path

Started 2026-12-11. The core is the UI-independent part of the player: engine, player cache, session logic,
HTTPS. C API in `core/include/boxtube.h`; `btcli` is its command-line check. Windows x64 only so far.

## What is in it

- `core/src/bt_core.cpp`: runtime wrapper, slim-player build, player cache with last-good fallback (the harness's
  `player-slim` / `player-cache` logic without measurement rows), `bt_resolve`, `bt_fetch`.
- `core/src/bt_http.cpp`: libcurl + mbedTLS. On Windows the trusted roots are read from the system store at run
  time and given to mbedTLS as a PEM blob; elsewhere `ca_file` is needed.
- `core/js/session.js`: the session logic, in JavaScript inside the engine (bootstrap page, player request,
  format URLs with `n` and signature solved). Ported from `harness/ref/accept.mjs`. HTTP comes from a new host
  function `__host_http` (QuickJS adapter only; the harness has a stub).
- Reused in place from `harness/native`: `engine.h`, `adapter_quickjs.cpp`, `platform_win.cpp`, `slicer.h`.
  Scripts are still read from `<root>/harness/js` and `<root>/core/js` at run time (not embedded yet).

Clients: `tv_simply` (default; boots from the watch page, solves with the `main` player build) and `tv_samsung`
(boots from `/tv`, `tv` build). One engine runtime per resolve; it is destroyed afterwards.

Rules the harness had only measured, now implemented: a damaged or insufficient slim file is rebuilt once with
the video's own challenges recorded; a version that still fails is put on the bad list and the newest other
good version of the same build answers; files of versions no longer on the good list are deleted; a 403 on the
first media request within 12 s of resolving is retried on the same URL (up to five times, 1.5 s apart).

## Build

```
scripts\vsenv.cmd x64 scripts\build-core-win.cmd      -> build\core-x64\boxtube_core.lib, btcli.exe (2.7 MB)
build\core-x64\btcli.exe <videoId> [--client tv_simply|tv_samsung] [--itag N] [--mb N] [--out file]
```

Needs `build/quickjs-ng/x64-clang/qjs.lib` and the libraries from `report/notes-desktop-build.md`.

## Checks (2026-12-11, logged out, one IP, videos aqz-KE-bpKQ and jNQXAC9IVRw)

| Check | Result |
|---|---|
| `tv_simply`, empty cache: slim player built, 37 formats, 2 MiB of itag 298 | HTTP 206; bytes identical to the harness's fetch of the same range (sha256 a4388811c29249d1) |
| `tv_simply`, cached player | 206 |
| `tv_samsung`, empty cache for the `tv` build, 42 formats | 206 |
| Second video, audio itag 251 | 206 |
| Slim file truncated to 20 KB | detected at load, rebuilt, 206 |
| Current version on the bad list, 98ec7f09 (sts 20794) good in the cache | fallback used, 206 |
| Current version on the bad list, nothing else | fails with the reason |
| mpv decode of core-fetched H.264 (itag 298), VP9 (247), Opus (251) | all decode |

Time and memory of `btcli` (resolve only; memory sampled every 20 ms, so approximate):

| Run | Resolve | Peak private | Peak working set |
|---|---|---|---|
| Empty cache (player download + slim build) | 2.5-2.7 s | 49.7 MB | 53.8 MB |
| Cached player | 0.8-1.8 s | 6.6 MB | 12.3 MB |

In these runs the first media request went out within a millisecond of resolve returning and was accepted each
time; the early-403 retry never fired. (The timing finding of 2026-12-08 measured from the player response; here
the n/signature solve and URL building sit in between, but that is well under a second.) Not understood.

## Open

- `tv_samsung` returns no title or author (its player response has no `videoDetails` here).
- A version on the bad list is never retried; the app needs a rule for when to try it again.
- Some audio itags appear twice (variants of the same format; not told apart yet).
- No PO token on this path: plain TV URLs did not enforce it when measured. WEB (SABR + attestation) is not ported.
- curl is built without zlib, so pages are fetched uncompressed (the watch page is about 1.5 MB).
- Not done: search/browse, streaming policy (chunking, buffering), libmpv stream callbacks, POSIX build of the core,
  embedding the scripts, more than one core per process, thread safety.
- The fallback test used a slim file for the older version built by the harness, not by the core.

## TV PO token, made only when needed (2026-12-11)

Decided with the user: the token code is in the core but stays dormant unless YouTube asks for it.

- `core/js/pot.js` + `mintPot()` in `bt_core.cpp`: jnn Create -> BotGuard snapshot (BotGuard runtime with the
  DOM shim) -> GenerateIT -> minter -> token bound to the session's visitor data. Up to four challenges, keeping
  the best grade (integrity token bytes; 60 = clean).
- The TV session is kept across resolves (`<data>/session-<client>.json`: visitor data and cookies), so one token
  serves every video. The token is saved in `<data>/pot-<client>.txt` and reused while younger than half its
  declared lifetime (ttl 43200 s, so 6 h).
- `pot_mode` 0 (default, "needed"): no token at resolve unless one was made earlier. `bt_fetch` makes one only when a
  download is refused (403), at the first refusal, then retries with it (since 2026-12-29, see below). 1 = never.
  2 = always (minted at resolve). `btcli --pot needed|never|always`.
- Test hook: `BT_TEST_POT_GATE=1` makes `bt_fetch` answer 403 to any request without a token.

Checks (live, logged out, tv_simply, aqz-KE-bpKQ and jNQXAC9IVRw):

| Check | Result |
|---|---|
| Mint at resolve (`--pot always`) | integrity token 60 bytes, first challenge, 456 ms |
| Second video in the same session | token reused, no new attestation |
| Media server judgement, SABR probe in the core's session (`accept.mjs --session ... --ext-pot core=...`) | core's token OK, OK; no token, corrupted, random: ATTESTATION_PENDING; the harness's own visitor-bound token OK x7 in the same session |
| Plain download link with and without the token | 206 both (no enforcement today) |
| Default mode, no refusal | no token made |
| Default mode, refusals simulated by the test hook | five early retries (7.5 s), then token made (465 ms), download 206 |
| Next video after that | saved token attached from the start, 206 |
| `--pot never` with the test hook | fails with 403 |

Raw rows: `results/2026-12-11/core-tv-pot.jsonl` (transcribed from the console; the run did not write its row). The on-demand trigger is only tested against the test hook:
whether YouTube would refuse plain TV links with a 403 if it started enforcing is an assumption. When the trigger
fires the first time, the user waits through the early-refusal retries (about 7.5 s) before the token is made.

### YouTube now enforces it on some videos: 60 s without a token (2026-12-29)

Measured logged out, tv_simply, fresh sessions, `btcli --pot never`. LXb3EKWsInQ (314 s): requests are accepted up to
the 60th second of the format and refused (403, from the first byte, on every retry) once they reach past it: sound
(itag 251) 0.90 MB = 56.9 s accepted, 0.96 MB = 60.7 s refused; picture (itag 303) up to 22 MB = 59.9 s accepted, the
next piece refused. aqz-KE-bpKQ is refused too (4 MB of sound); dQw4w9WgXcQ is not. With a token everything is accepted.
The player slicing is not involved: the same address works once the token is attached.

The first 1 MB piece of sound can already reach past 60 s, so such a video started only after five useless retries
(7.5 s). `bt_fetch` now makes the token at the first refusal; the timed retries (1.5 s apart, the "timing finding")
follow only if the token could not be made or did not help. After a failure no new token is tried for a minute.

| Check (fresh profile each) | Result |
|---|---|
| LXb3EKWsInQ, 4 MB of sound | one refusal, token in 315 ms, all fetched in 587 ms (token included) |
| aqz-KE-bpKQ, 4 MB of sound | one refusal, token in 328 ms, 638 ms |
| dQw4w9WgXcQ, 3 MB of sound | no refusal, no token |
| Test hook `BT_TEST_POT_GATE=1` | one refusal, token, 206 |
| Same, token making broken | one try at a token, five timed retries, then 403 |

During these runs YouTube shipped player 7b29c0e6 (sts 20797); the core built its slim player without changes.
## Streams for the player (2026-12-11)

`bt_stream_open/read/seek/size/cancel/close`: a read-ahead reader over one format, for libmpv's stream callbacks.
A worker thread fetches 1 MiB ranges from the read position up to the read-ahead (the app uses 4 MiB per stream),
drops chunks behind the position, and abandons a download the reader has seeked away from. Video and audio are
two streams read at the same time: `bt_fetch` now uses one curl handle per thread, errors are per thread, and
`bt_resolve` and the on-demand PO token mint are serialised on the core's mutex. Checked through the desktop app:
playback from a link's start time, seeks to 25% and 90% of a 10:34 video.
## Video lists: search and home (2026-12-11)

`bt_search`, `bt_home` and `bt_image`. Lists come from tv_simply, in the same logged-out session as playback
(`session-tv_simply.json`). Probe of the clients on one query and the home page (logged out, six requests, raw
responses not kept):

| Client | Search | Home | Next page |
|---|---|---|---|
| tv_simply (TVHTML5_SIMPLY) | 48 KB, 16-20 videos | 52 KB, 24 videos | none |
| TVHTML5 | 989 KB, 16 videos + 85 Shorts | empty | yes |
| WEB | 1.1 MB, 17 videos + ads | empty when logged out | yes |
| MWEB | 185 KB, 16 videos + 8 Shorts | not tried | yes |

tv_simply is the smallest and the only one with a logged-out home page, so lists use it; one page only. MWEB is the
candidate if more search pages are wanted. The home page follows the connection's region. Thumbnails: the widest
16:9 picture up to 480 pixels wide (about 30 KB), fetched through the core; only i.ytimg.com and *.ggpht.com.
Checked with `btcli search <query> --thumb` and `btcli home` (645 and 724 ms) and in the desktop app (home grid,
search, opening a result).

## Web lists, paging and the watch page (2026-12-11)

Lists now come from the web client (`WEB`, logged out) by default, so search, related videos and the home page match youtube.com; `bt_config.lists = 1` keeps the one-page tv_simply lists for small devices. Code: `core/js/web.js` (`bt_web`), sharing session.js's visitor and cookies through `__bt`. The web client version comes from the page (`INNERTUBE_CLIENT_VERSION`, refreshed weekly, kept in the session file).

API added: `bt_list_has_more` / `bt_list_more` (next page from the continuation token), `bt_list_message` (the page's own text when it has no videos), `bt_item` channel_id / channel_avatar / snippet, `bt_watch` + `bt_page_field` + `bt_page_related` + `bt_page_free`. Ads, Shorts shelves and playlists are left out. `bt_image` accepts any `*.ytimg.com`, `*.ggpht.com` and `yt3.googleusercontent.com`.

| Check (btcli, logged out) | Result |
|---|---|
| `search "blender open movie" --pages 1 --thumb` | 17 videos in 1455 ms (first call fetches the web page for the client version), next page 18 in 803 ms; thumbnail 35 KB, avatar 1.8 KB |
| `watch WhWc3b3KhnY --pages 1` | 864 ms: title, 11,048,005 views, Premiered Apr 4, 2019, 382K likes, Blender Studio (verified, 578K subscribers), 1457-character description; 20 related, next page 20 in 456 ms |
| `home` | 0 videos, message "Try searching to get started" (what youtube.com shows logged out) |

## The home page: viewing reports and topic chips (2026-12-11)

Logged out, youtube.com's home page is a feed built from what this visitor (the anonymous cookie in the session file) has watched; with no history it is only the "Try searching to get started" message. YouTube learns what was watched from its player's viewing reports. Our playback goes through the TV client, which reported nothing, so the home page stayed empty.

The TV player answer names the same report addresses as the web player (`playbackTracking.videostatsPlaybackUrl` and `videostatsWatchtimeUrl` on s.youtube.com). The core keeps them with the resolved video (with the session cookies and a 16-character playback nonce) and sends them on request: `bt_report_start` once playback has begun, `bt_report_watched(from, to, position, paused, final)` for each played stretch. `bt_config.no_reports = 1` turns them off. Starting over with no history means a new session file, and with it a new visitor.

| Check (logged out) | Result |
|---|---|
| Web player (`/player`, WEB client) for the report addresses | refused, "The page needs to be reloaded" (needs the web player's own setup); not used |
| TV player answer | carries both addresses |
| Reports for 3 videos (start + 120 s of watch time each) | 204 each; the web home then answered 689 KB: 22 videos, a Shorts shelf, 21 chips, next page |
| The desktop app playing one video for 45 s, then leaving it | home led by that video and similar ones; new chip "Christmas carol" |

Home chips: `bt_list_chip_count` / `bt_list_chip` / `bt_list_chip_open` (`btcli home --chip N`). "All" has no token (it is the home page itself). A chip page (Gaming: 34 videos in 448 ms) comes as one page with no next page, as on youtube.com.

## Channel pages (2026-12-11)

`bt_channel(id)` opens a channel (web `browse` with the channel id) on its Home tab. The header comes from `pageHeaderViewModel`: title, handle, subscribers, video count, verified, avatar, banner and description. The tabs are taken from the page, so their `params` are never hard-coded. Only the ones shown so far are listed: Home, Videos and Live, recognised by the name inside their params ("featured", "videos", "streams"); Shorts, Playlists and Posts come with step 6. `bt_channel_tab` opens one. On the Home tab the videos come grouped in shelves (`bt_list_shelf`, `bt_item.shelf`), starting with the featured video (`channelVideoPlayerRenderer`). Shelves without videos (Shorts, channels, posts) are dropped. Videos and Live carry the Latest / Popular / Oldest sort chips (`chipViewModel`, opened with `bt_list_chip_open`) and next pages. `btcli channel <id> [--tab N] [--chip N] [--pages N]`.

| Check (Blender Studio, logged out) | Result |
|---|---|
| Home tab | 924 ms; header complete; tabs Home, Videos, Live; featured video + 8 shelves (68 videos) |
| Videos tab | 1033 ms, 30 videos, chips Latest* / Popular / Oldest; next page 30 in 223 ms |
| In the app | banner, header, tabs, shelves; Videos grid; Popular reorders; scrolling loads further pages |

## TLS from several threads (2026-12-11)

Pictures failed now and then with mbedTLS errors: "not correctly signed by the trusted CA", a handshake failure, and -0x3B00 ("invalid public key"). The cause was threads. mbedTLS 4's crypto layer (PSA) is thread-safe only when built with `MBEDTLS_THREADING_C`, and it was built without it. The app downloads pictures on 6 threads, so parallel handshakes overwrote each other's keys. `btcli` fetches one picture at a time and never showed the errors. One app session (home, a search with paging, a channel's Videos tab with paging) went from 34 picture errors to none, and playback still works.

- mbedTLS is now built with `MBEDTLS_THREADING_C` and `MBEDTLS_THREADING_ALT`. `core/mbedtls/threading_alt.h` gives the mutex and condition types the layout of Windows SRW locks and condition variables.
- `Http::globalInit` installs the lock functions with `mbedtls_threading_set_alt`, then calls `curl_global_init`. It runs once per process, from the `Http` constructor, because curl would otherwise start mbedTLS without its locks (`curl_easy_init` then fails).
- The two defines change mbedTLS's struct layouts, so mbedTLS, curl and the core are all compiled with them. The build scripts pass them through `CFLAGS` and rebuild from scratch when an old build folder lacks them.
- On Linux and ARM, `MBEDTLS_THREADING_PTHREAD` does the same.

The Windows root store on this PC also lacks Google's GTS roots: Windows adds roots only when it needs them, and mbedTLS can't fetch them. So on Windows the core now trusts the store plus `core/certs/cacert.pem`, which is Mozilla's root list from curl.se (see `core/certs/README.md`). This applies only when no `ca_file` is given.

## Comments, playlists, Shorts and live (2026-12-11)

**Comments.** The watch page carries the comments' first token (page field `_comments`). `bt_page_comments` opens it; `bt_list_more` pages on, `bt_list_chip_open` switches the order (Top / Newest, from `sortFilterSubMenuRenderer`), `bt_list_field(l, "count")` gives "12,129 Comments". A comment is a `commentViewModel` whose text, author and counts live in a separate entity (`frameworkUpdates.entityBatchUpdate.mutations`, matched by `commentKey`); the creator's heart is in the toolbar-state entity. `bt_comment` holds author, channel, avatar, age, likes, reply count, text and the flags creator, verified, hearted, pinned. `bt_comment_replies` opens one comment's replies, which page like any list. `btcli comments <id> [--chip N] [--replies N] [--pages N]`.

**Playlists.** `bt_playlist(id)` is the playlist page (web `browse` with "VL" + id): title, owner and owner id, avatar, video count, views, updated, description, picture, and the numbered videos. `bt_watch_in(video, playlist, index)` is the watch page in a playlist: page fields `playlist_*` and the panel's entries (`bt_page_playlist`). YouTube corrects a wrong index. Playlists also appear in lists (`bt_item.type` 2, `playlist_id`; the video count is in `views`). Mixes (`RD...`) are left out: they are endless and made for the viewer. A playlist's owner is the part of the first row that links to a channel; a channel's own Playlists tab has only "Playlist" there.

**Shorts.** Shorts shelves (`shortsLockupViewModel`, `reelItemRenderer`) are kept now: shelf kind "shorts", items of type 1. Within a page, results after a shelf form a run of kind "list", so a client lays the page out in order. Channels add the Shorts and Playlists tabs. A Short plays like any video.

**Live.** The TV player answer of a live broadcast has an HLS address and no formats. Its path carries an `n` value that must be transformed like the one in stream addresses (otherwise segments answer 403), and the PO token goes on as `/pot/<token>`. The media playlist is 4 MB (a 4-hour window), so the core reads it once and then builds segment addresses itself from the sequence number (`/sq/N/`). `bt_live_open` streams the variant up to a height, starting two segments behind the newest. A segment not yet made is held by the server about 7.6 s, then answered 404, so the core retries every second; 8 misses in a row end the stream.

| Check (logged out) | Result |
|---|---|
| Comments, CLI | 20 in 1178 ms, "12,129 Comments", Top / Newest; 9 replies in 178 ms with a next page |
| Playlist page | 509 ms, 43 numbered videos, header complete |
| Watch in a playlist | 43 entries in the panel, current index set |
| Search with Shorts and playlists | 23 results, a playlist, a Shorts shelf of 5, then the next run |
| Channel tabs | Home, Videos, Shorts (48), Live, Playlists (15) |
| Live (CBS News, 720p) | first bytes after 1.46 s, 4.2 MB in 5.2 s; mpv sees H.264 1280x720 60 fps + AAC |

## Account sign-in, opt-in (2026-12-12)

The user decided that BoxTube may sign in to a YouTube account as an opt-in; logged out stays the default. `core/js/account.js`, `core/src/bt_secret.cpp`; API `bt_signin_start` / `bt_signin_poll` / `bt_signed_in` / `bt_account_info` / `bt_signout`; `btcli signin | account | signout | subscriptions`.

- **Sign-in is the TV app's OAuth device flow.** The TV app's OAuth client (id and secret) is read from its start page `https://www.youtube.com/tv` (`clientId:"…",u:"…"`) at every sign-in, not kept in the code. The scope is the TV app's (`http://gdata.youtube.com https://www.googleapis.com/auth/youtube-paid-content`, from its main script). `POST /o/oauth2/device/code` returns a user code and `https://www.google.com/device`; the person enters the code there in their own browser; `POST /o/oauth2/token` with `grant_type: http://oauth.net/grant_type/device/1.0` is polled until they approve. Refresh is a JSON `POST /o/oauth2/token` with `grant_type: refresh_token`, as the TV page does it. Sign-out revokes the refresh token at `https://oauth2.googleapis.com/revoke`.
- Worked on 2026-12-12 with the user's own account (second code; the first was entered twice, and Google answered `access_denied` for it).
- **The account file** `<data>/account.bin` is encrypted for the Windows user with DPAPI; elsewhere it is an owner-only file. After a runtime boots, the core hands it to `bt_use_account`, which refreshes the access token when it is within 5 minutes of expiry and writes it back.
- **Only the full TV client accepts the token.** With `Authorization: Bearer`, WEB, MWEB and TVHTML5_SIMPLY answer `400 INVALID_ARGUMENT`; TVHTML5 (client name 7) answers signed in (`logged_in=1`). So `http()` adds the token only to requests sent as client 7, and everything else (web lists, tv_simply playback) stays logged out while an account is saved.
- Signed-in playback through TVHTML5 (`--client tv_samsung`) works: 42 formats, 1 MB of itag 299 fetched. Its `videoDetails` came back without title and author.
- **The account's lists come from the TV client** (`core/js/tv.js`, `bt_tv`): `browse FEsubscriptions` (subscriptions feed) and `browse default` (signed-in home) are `tvBrowseRenderer` pages of `shelfRenderer` > `horizontalListRenderer` > `tileRenderer`. A tile has `contentType` (`TILE_CONTENT_TYPE_VIDEO`, `_SHORTS`, `_PLAYLIST`), the picture and duration in `tileHeaderRenderer`, and the channel, views and age as `lineItemRenderer`s with spelled-out accessibility labels; the channel id is only in its long-press menu. Ads in the home page are tiles without a content type, opening a `commandExecutorCommand`; they are skipped. The subscriptions feed comes in several untitled shelves, written as one grid. Next pages: `nextContinuationData`, `browse {continuation}`, read from `continuationContents`; list tokens are `tv:<token>` so `bt_list_more` sends them back to `bt_tv`. The client version comes from the `/tv` page and is kept a day in the saved session.
- Checked 2026-12-12 after the user added subscriptions: 15 videos per page, newest first, next page 15 more; logged out, `bt_subscriptions` fails with "not signed in".
