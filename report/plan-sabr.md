# Plan: SABR playback and downloads (2026-12-13)

SABR (server ABR) is YouTube's newer streaming protocol: instead of one plain address per format, the client POSTs a
protobuf request (what it wants, what it has buffered, the playback time, a PO token) and the server answers in UMP
packets carrying media and control messages. The WEB client is SABR-only already; the TV clients BoxTube plays with
still get plain addresses, but also a SABR address. This plan is for the day they lose the plain ones.

## Why it fits

The app never hands mpv a web address. mpv reads each track as bytes through the core (`bt_stream`, the `bt://`
streams in `mpvitem.cpp`), and downloads use `bt_fetch`. SABR media packets say which bytes of the original file they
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
