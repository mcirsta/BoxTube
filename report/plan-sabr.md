# Plan: SABR playback and downloads (2026-12-13)

SABR (server ABR) is YouTube's newer streaming protocol: instead of one plain address per format, the client POSTs a
protobuf request (what it wants, what it has buffered, the playback time, a PO token) and the server answers in UMP
packets carrying media and control messages. The WEB client is SABR-only already; the TV clients BoxTube plays with
still get plain addresses, but also a SABR address. This plan is for the day they lose the plain ones.

## Why it fits

The app never hands mpv a web address. mpv reads each track as bytes through the core (`bt_stream`, the `bt://`
streams in `playeritem_mpv.cpp`), and downloads use `bt_fetch`. SABR media packets say which bytes of the original file they
carry (`MEDIA_HEADER`: start byte, length, segment number, start time), so the core can rebuild the same file it now
downloads by address. With SABR behind `bt_stream` and `bt_fetch`, the player, the quality menu, downloads and MP3
conversion stay as they are.

## Audio/video sync

Not a SABR question as such: mpv plays the video and the external audio track by their own timestamps against the
audio clock; a slow stream stalls playback, it does not drift. Seeks go by time on each track's own index. If SABR
rebuilds the files byte for byte, mpv reads exactly what it reads today. The SABR-specific risks, covered in step 2:

- **Starvation.** One session feeds both tracks and the server decides what to send from what we report as
  buffered. Reporting both tracks' buffered ranges correctly is part of the session; getting it wrong would show as
  stalls, and the checks in step 6 look for them (time to first frame, stalls on seeks, a long video to the end).
- **Wrong bytes.** The server could send another format than the one a track holds. Every media packet is checked
  against the track it fills (itag, last-modified, byte range inside the file); a mismatch is an error, never
  written.

## RAM and CPU

The core never holds a file or a whole segment. The UMP parser works on curl's buffers as they arrive and copies only
the small control parts (headers, policies, a few hundred bytes); media bytes go from the network buffer straight to
the caller with their offset in the file, once. Per session: a few kilobytes plus what the caller keeps (mpv's own
cache, the download's file). No protobuf library, no per-byte work beyond that one hand-over.

## Steps

0. **Find out, in Node** (`harness/ref/`). Rebuild one track over SABR and compare it byte for byte with the same
   track downloaded by address (the TV clients still give both). Settle: whether the init segment and the index come
   through byte for byte; whether the server keeps to the chosen format; how a jump in time (seek) behaves; backoff
   and redirects; which client's SABR address works with the token we can mint (TV visitor-bound).
1. **The protocol in C++.** A small protobuf writer/reader and the UMP splitter (no new library); a session per video
   that builds requests (formats, playback time, buffered ranges, PO token, echoed playback cookie and context
   updates) and reads answers (media, next-request policy, context updates, redirects, errors, token status). Runs
   on the network thread with curl.
2. **SABR behind `bt_stream`.** One session per video, two tracks; each track a file of its known size filled segment
   by segment. A read at a position not received yet becomes a request at the matching time (from the index, or an
   estimate refined by what arrives). Read-ahead and cancel as now. Buffered ranges of both tracks in every request;
   format check on every packet.
3. **SABR behind `bt_fetch`.** Downloads walk the file in order.
4. **Choosing SABR.** Used when the formats come without addresses but a SABR address is there. A switch forces it
   for testing: `btcli --sabr`, and a setting in the app.
5. **PO token.** The TV visitor-bound token from `pot.js`; on "pending" or "required", mint again and go on.
6. **Checks.** btcli downloads over SABR byte-identical to the address path (H.264, VP9, AV1; AAC, Opus). In the app
   with SABR forced: time to first frame, seeks back and forth, quality changes, a long video to the end, no stalls.

Out of scope at first: live streams (their own path today) and SABR with the WEB client (its token).

Risks: message layout changes (we follow LuanRT/googlevideo's definitions); token acceptance; and if step 0 finds the
file cannot be rebuilt byte for byte (say the index never comes), the core has to make its own seekable stream for
mpv, a bigger job.

## Findings

### Step 0, 2026-12-13 [live]

Tools: `sabrRebuild` in `harness/ref/sabr.mjs`; `accept.mjs --client tv_simply --sabr-client same --itag N --mb N
--save-media PLAIN --sabr-rebuild OUT` rebuilds the format of the plain download over SABR from the same player
response and compares the two, then tries a seek (`sabr_seek`, nothing buffered, start at `--seek-pct` of the length).
Raw runs: `build/work/sabr/results.jsonl`. Client TVHTML5_SIMPLY; video dQw4w9WgXcQ unless stated.

- **Byte for byte.** Every track rebuilt over SABR is identical to the same format downloaded by address:
  - itag 140 (AAC): the whole file, 3,449,447 bytes in 22 requests;
  - itag 136 (720p H.264, MP4): the whole file, 26,455,880 bytes, last segment included;
  - itag 247 (VP9, WebM): the first 8 MB.
  So the core can keep handing mpv the same files it does today.
- **Init and index come first.** The first packet of each track is the init segment, and it holds the index as well:
  bytes 0 to the end of `indexRange` (the MP4 `sidx`, the WebM Cues). It arrives at once, so the demuxer has its
  seek table before the first media segment.
- **Seeking.** A request at time T with nothing buffered gets the init segment again, then the segment containing T,
  with its byte offset. For example, at 1:46.5: audio segment 11 from 1:39.8 at byte 1,617,168, and video segment 20
  from 1:41.9 at byte 12,741,090. A read at a byte position maps to a time through the index, which we always have.
- **Formats kept.** The server sent only the formats asked for, with no foreign itags, mismatched last-modified
  values or out-of-file ranges, in every run including 720p.
- **Both tracks together.** Every answer carried audio and video for the same stretch of time, about 10 s per request.
  Reporting both tracks' buffered ranges was enough; no track starved.
- **PO token.** On dQw4w9WgXcQ the server answered OK with or without a token. On aqz-KE-bpKQ, where enforcement is
  on, it answered ATTESTATION_PENDING without a token or with a corrupted one, and OK with the TV visitor-bound token
  our engine mints. The token path we already have is the one SABR needs.
- **Not seen:** backoff (`NEXT_REQUEST_POLICY` backoff time), redirects (`SABR_REDIRECT`), `SABR_ERROR` and context
  updates. The core must still handle them; the request numbers and fields are known from googlevideo.
- **The fallback client:** per section 2 of `notes-acceptance.md`, `tv_samsung` gets no SABR address. If the plain
  addresses go, SABR means TVHTML5_SIMPLY or TVHTML5 (both have one).

Conclusion: no need for the core to make its own seekable stream. Steps 1-3 stand as planned. Step 2's read-at-a-byte
becomes: look the byte up in the index (from the init segment), request the segment's start time, then fill the file
image as packets arrive.

### Step 1, 2026-12-13 [live]

Code: `core/src/bt_sabr.{h,cpp}` (protobuf writer/reader on views, incremental UMP parser, the session: requests with
buffered ranges, playback cookie and SABR contexts echoed; answers checked per packet), `bt_sabr_fetch` in
`bt_core.cpp` (the session over a video's tracks; on "attestation pending/required" it mints the TV session token
once and sends it), the SABR fields from `session.js` (`sabr_url` with n solved, `sabr_config`, `sabr_client`; per
format last-modified and xtags). Media goes from curl's buffer to the caller; a request is about 10 s of both
tracks. Test: `btcli sabr <id> --itag N [--aitag N] [--audio-only] [--start MS] --out BASE [--compare]` writes each
track at the offsets SABR gives, then fetches the same bytes by address and compares.

All identical to the plain download, whole files, TVHTML5_SIMPLY, dQw4w9WgXcQ:
- 136 (720p H.264) + 140 (AAC): 29.9 MB in 1.8 s;
- 247 (VP9) + 251 (Opus): 21.1 MB in 1.7 s;
- 399 (1080p AV1) + 140: 33.9 MB in 1.9 s; btcli's peak working set 15.7 MB for the whole run (JS engine, resolve,
  SABR, compare);
- `--start 100000`: from 1:40 to the end, 1.0 s;
- aqz-KE-bpKQ (token enforced), 140: "attestation pending", token minted (integrity 60 bytes) and sent, the whole
  10.3 MB track identical.

### Step 2, 2026-12-13 [live]

Code: `bt_sabr_stream_open` (`boxtube.h`): the two streams of a playback, opened one call each with the same formats,
join one feed (`SabrFeed` in `bt_core.cpp`) with one session and one worker thread. Each track keeps the segments
around its reader, keyed by file offset, filled as they arrive; a segment that comes again (after a seek) adds only
bytes not held. Behind the reader 1 MB is kept, ahead the read-ahead plus about 30 s of the format's bytes (one
answer is 10 s of both tracks and cannot be asked smaller). A read where nothing is held becomes a request at the time
of that byte: the start of its segment in the track's index, read from the init segment (`sabr::readIndex`: MP4
sidx, WebM Cues). Requests go on where the session's run of each track ends; anywhere else is a jump (buffered
ranges cleared, init segments again if the init bytes are wanted). A seek far from the answer in flight stops it.
Errors retry three times; RELOAD_PLAYER_RESPONSE, a refused token or five empty answers end the stream with the error.

Test: `btcli sabrplay <id> --itag N [--aitag N] --ref BASE [--plan "pct:MB,..."]` reads both tracks on two threads
as a player does, seeking to shares of the files (byte positions inside segments), and checks every byte against
files `sabr --compare` showed identical to the plain download.
- 399 (AV1) + 140, seeks to 0, 50, 10 and 90 %: all identical; first bytes after a jump 0.07-1.0 s.
- 247 (VP9 WebM) + 251 (Opus WebM), the same seeks: all identical (the Cues reader).
- 247 + 251 from start to end: identical, and bytes over the network equal to the file sizes (nothing twice), 1.4 s.
- aqz-KE-bpKQ (token enforced), 134 + 140 to the end: identical, network bytes equal to the file sizes, 2.6 s;
  btcli's peak working set 17.5 MB for the whole run.

Not checked yet: the app (mpv's own way of reading, cancel on stop, quality changes). It needs the switch of step 4.

### Step 4, 2026-12-13 [live]

Choosing SABR: `bt_use_sabr(v, video, audio, force)`: the video has a SABR address, neither format is muxed, and one
of them has no address of its own, or force. `session.js` now keeps formats without an address when the answer has a
SABR address (not muxed ones); `bt_fetch` refuses them with "this format has no address (SABR only)" until step 3.
Switches: in the app, Playback > "Always stream over SABR" in both menus (`StreamingChoices.qml`, setting
`playback/sabr`, read when a video starts; the stream line then ends in "SABR"); in btcli, `--sabr` on
`--stream-test`, and the format list marks formats that are SABR only.

The app with SABR forced (a separate test profile, `BOXTUBE_DATA`), dQw4w9WgXcQ at 1080p H.264 + Opus:
- First run: playback stuck at 0 while the video stream downloaded about 20 MB/s. mpv opens the external audio a
  moment after the video; the first answer's audio, init segment included, came while no audio reader was open and
  was dropped, but the server counts it as sent and did not send it again. Fixed: a track without its init segment
  asks for it again (a jump with the init segments). Also added: answers that do not move any reader on (four in a
  row) end the stream with an error instead of going on.
- After the fix: plays from the start without stalls (1 frame dropped at the start); mpv's cache reads about 160 s
  ahead as it does on the plain path; the video stream took 82.3 MB for an 80.9 MB file (the first seconds twice,
  from the init jump). A link with t=120 starts at 120.0 s without a stall. Closing the window while streaming: the
  app exits in 0.7 s.
- btcli checks of step 2 repeated after the change: identical.

Not checked by me: seeks during playback and quality changes in the app (keys and clicks need the window in front).

### Step 3, 2026-12-13 [live]

`bt_download` goes over SABR when `bt_use_sabr` says so (formats without addresses, or `bt_force_sabr`: btcli
`--sabr`, in the app the Playback setting, read when a download starts). One thread runs one session for both tracks
(`bt_sabr_fetch`), each byte into its part file at its offset; a gap or a short track is an error; then the same
join or MP3 encoding as before. A video alone takes the smallest separate audio format along (the session needs an
audio track; its bytes are dropped). Cancel stops the session at the next packet.

btcli, dQw4w9WgXcQ, each kind by address and over SABR:
- 136 + 140 to MP4: identical files (29,968,847 bytes); 2.1 s over SABR, 1.5 s by address.
- 140 alone to M4A: identical.
- 247 + 251 to MKV: same size, 60 bytes differ, all in the header (Matroska's random segment UID).
- 251 alone to Opus (Ogg): same size; differs like two downloads by address differ from each other (1,724 against
  1,726 bytes: Ogg's random stream serial in every page, and the page checksums).
- 140 to MP3 over SABR: saved (5.1 MB).
- In the app with the Playback setting on: a video saved to MP4 (11.5 MB); not opened in a player here. Downloads now log
  "SABR: fetching itag A and V" so the log shows which way they went.

Also: a narrow player no longer pushes the control-bar buttons out of view when the stream details are on (the line
shortens with "…"); reads stopped by a cancel say "cancelled".

### Step 5, 2026-12-13 [live]

`SabrPot` in `bt_core.cpp`, after every answer, for playback and downloads alike: StreamProtectionStatus 2 (pending)
or 3 (required) without a token sends the session's (saved, or minted); with a token the server has already seen,
it mints a new one, skipping the saved one (`sessionPot(..., fresh)`: a badly graded token, or one expired in a
long session), twice at most until the server says OK again. Status changes are logged ("SABR: attestation
pending/OK"). With nothing left to try, "required" without media ends the stream or download with the error.
Test hook: `BT_TEST_SABR_BAD_POT` starts a session with a corrupted token.

aqz-KE-bpKQ (token enforced), itag 140 to M4A over SABR:
- the saved token: OK from the first answer;
- corrupted token: pending, a new token minted (integrity 60 bytes, 0.4 s), OK;
- an empty profile (no token): pending, the session's token minted and sent, OK;
- the three files identical.
Streams (`--stream-test --sabr`, 134, corrupted token): pending, new token, OK; all bytes checked identical
through the test's seeks.

Not seen: "required" (the server stops sending). Without a token the TV client stays "pending" and keeps sending
for at least a minute (yt-pot-debug skill), so the token goes out long before.

### Step 6, 2026-12-13 [live]

Downloads, the last kind: 399 (AV1) + 251 (Opus): both tracks identical to the address download (`sabr --compare`);
to MKV over SABR the same size as by address, 60 bytes different, all in the first 641 (the header's random UID).
With step 3 that covers H.264, VP9, AV1, AAC and Opus.

Start in the app (test profile, 720p, dQw4w9WgXcQ, three runs each, alternating; timestamps by
`QT_MESSAGE_PATTERN`): from "playing" to the decoder starting, over SABR 0.61, 0.46, 0.47 s; by address 0.49,
0.51, 0.45 s; playback moving by the first one-second log tick in every run. No difference.

A long video to the end in the app (test profile, aqz-KE-bpKQ, 10:34, token enforced, 720p60 H.264 + Opus, SABR
forced; the app build of step 4, before the token renewal of step 5): a token minted on "pending", then played to
634.5 s, the end, in 700 one-second ticks with no stall; the buffer never under 15 s until the last seconds (mpv's
cache reading ahead). The video stream took 160.9 MB for a 160.0 MB file (the first seconds twice, as in step 4).
Frames dropped: 72 of 38,073 (0.2 %), 15 at the start and a few every 17 s or so, a rhythm that is not SABR's (one
request per 10 s, and the cache was far ahead); not compared with the address path.

Seeks in the app (test profile, aqz-KE-bpKQ, 720p60, SABR forced, the app with step 5), by messages posted to
the window: clicks on the seek bar to 10 %, 90 % and 30 % (twice each), from a paused player. Each one answered
at once (the position the nearest keyframe: 59.9, 574.6, 188.7 s); outside what was held, a SABR jump to there,
and mpv's cache back to 60-240 s ahead within 1-2 s; back inside what was held, no request. Playing on from a
seek moved at once. 214 one-second ticks, no stall, no read error.
Not covered this way: seeking while playing (posted moves give no hover, so the bar is hidden and the first click
pauses) and keys (posted key presses do not reach the player); left to a hand test, with quality changes and a
playlist download.

Hand test in the app (your profile, SABR forced): 1080p H.264, then a change to 2160p AV1 at 8 s, seeks back and
forth around 5:50; 379 one-second ticks, no stall, no read error (the old streams' reads end "cancelled" on the
quality change, as they should).

Found in that log: at 2160p the requests alternated between the playing time and times far ahead (90, 130 ... 710
s). Two causes, both fixed:
- The feed's read-ahead was 4 MB per track: 3 s of 4K video, but 4 minutes of Opus. It is now a span of time, the
  same for both tracks (what the read-ahead in bytes gives the heavier track, 10 s at least); logged as
  "SABR: read-ahead N s (A KB audio, V KB video)".
- mpv read the separate audio file 64 MB ahead (all of it), far past the video. For SABR playback the app now sets
  mpv's cache-secs to 60 (the default otherwise), so both tracks are read about as far.
Each far request carried ~10 s of 4K video the video track does not keep: bytes thrown away.

Measured, test profile, aqz-KE-bpKQ, 95 s from the start, pos + mpv's buffer reached at the end:
| run | requests (jumps) | network | played + buffered |
|---|---|---|---|
| 2160p AV1, by address | - | 170.9 MB | 159.6 s |
| 2160p AV1, SABR, before | 13 | 180.9 MB | 159.2 s |
| 2160p AV1, SABR, both fixes | 1 (the start) | 178.2 MB | 152.7 s (60 s cap) |
| 1080p H.264, by address | - | 109.1 MB | 258.3 s |
| 1080p H.264, SABR, both fixes | 1 (the start) | 71.9 MB | 152.9 s |
The 1080p SABR run is what the file's average rate gives for that span (445 KB/s, plus audio): nothing twice
but the start. At 4K the start sent twice is ~10 MB: the first answer arrives before mpv opens the audio (mpv
opens it only after reading the video's start, so waiting for it does not work: tried, 2 s later start).
`sabrplay` again (399+140 and 247+251 with seeks, 134+140 to the end): all bytes identical; network now 3-14 %
over the file sizes there, as its two readers run unpaced and drift apart in time (a player keeps them together).

Still to do by hand: a playlist download over SABR.
