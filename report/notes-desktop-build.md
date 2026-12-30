# Desktop build: third-party libraries (Windows x64)

**Since 2026-12-30 Windows and Linux play with our own player and mpv is no longer built: see the last two sections.** What is said of mpv
before it is kept as the record of how it was; its scripts and patches are in the git history (before that date).

Decided 2026-12-11: libmpv for playback, libcurl + mbedTLS for networking in the core, GPL v3 for the project
(`LICENSE`). Front-ends: Qt 6 (Qt Quick) on the desktop, SDL3 + RmlUi for the TV client, over one C/C++ core.

## Sources (unpacked under `third_party/`, not committed)

| What | Version | Source |
|---|---|---|
| curl | 8.24.0 | github.com/curl/curl release tarball |
| mbedTLS | 4.3.0 | github.com/Mbed-TLS/mbedtls release tarball (sha256 checked) |
| mpv | 0.42.0 | github.com/mpv-player/mpv tag tarball |
| libass | 0.17.5 | github.com/libass/libass release tarball, copied to `mpv-0.42.0/subprojects/libass` |
| FFmpeg | Meson port, branch `meson-9.0` (7bf528d) | gitlab.freedesktop.org/gstreamer/meson-ports/ffmpeg |
| libplacebo | v7.387.0 | code.videolan.org/videolan/libplacebo (recursive clone) |
| FreeType 2.15.0, HarfBuzz 13.0.1, FriBidi 1.0.18, zlib 1.3.2 | Meson wrapdb | `meson wrap install <name>`; zlib came from the wrapdb mirror (zlib.net answered 404) |
| shaderc | v2026.5 | github.com/google/shaderc tag archive, into `third_party/shaderc-2026.5` |
| glslang, SPIRV-Tools, SPIRV-Headers | d1af4663, bae21b0e, fb137942 (the revisions shaderc's `DEPS` pins) | github.com/KhronosGroup archives, into `shaderc-2026.5/third_party/` |
| SPIRV-Cross | vulkan-sdk-1.4.363.0 (C API 0.68) | github.com/KhronosGroup/SPIRV-Cross tag archive, into `third_party/SPIRV-Cross-1.4.363` |
| Meson 1.12.1 | PyPI, into `tools/python` | |
| NASM 3.02 | nasm.us, into `tools/nasm` | |
| Mozilla CA bundle | 2026-12-03 | curl.se/ca/cacert.pem, 189 KB, sha256 checked against curl.se/ca/cacert.pem.sha256; in `core/certs/` |
| Qt Image Formats | 6.12.1 (bundled libwebp) | download.qt.io `qtimageformats-everywhere-src-6.12.1.tar.xz`, 1.8 MB, sha256 checked; only the WebP plugin is built (`scripts/build-webp-win.cmd`) |

Wraps `ffmpeg.wrap` and `libplacebo.wrap` are written by hand in `mpv-0.42.0/subprojects` (wrap-git, depth 1);
fetch with `python -I -m mesonbuild.mesonmain subprojects download -j 1` (the parallel fetch hits a lock error
on Windows).

## Build

```
scripts\vsenv.cmd x64 scripts\build-mbedtls-win.cmd     -> build\third_party\mbedtls-x64
scripts\vsenv.cmd x64 scripts\build-curl-win.cmd        -> build\third_party\curl-x64 (static libcurl, curl.exe)
scripts\vsenv.cmd x64 scripts\build-ffmpeg-dl-win.cmd   -> build\third_party\ffmpeg-dl-x64 (static, for downloads and the player)
scripts\vsenv.cmd x64 scripts\build-dav1d-win.cmd       -> build\third_party\dav1d-x64 (static)
scripts\vsenv.cmd x64 scripts\build-webp-win.cmd        -> Qt's WebP plugin
scripts\vsenv.cmd x64 scripts\build-desktop-win.cmd     -> build\desktop-x64\boxtube.exe
```

mbedTLS and curl build with MSVC; mpv and its dependencies with clang-cl from the VS build tools
(`scripts/mpv-clang-cl.ini`). mpv configuration: Direct3D 11 and OpenGL render APIs, WASAPI, D3D11VA decoding;
no Vulkan, Lua, JavaScript. FFmpeg is built with its default component set (not
trimmed yet).

What had to be changed to build with this toolchain:

- HarfBuzz defaults to C++11, which the MSVC 14.51 standard library rejects: `-Dharfbuzz:cpp_std=c++17`.
- mpv passes `--codepage=65001` to the resource compiler; Microsoft `rc.exe` wants `/c65001` (patch 1).
- With `d3d-hwaccel` on and the D3D11 renderer off, `vf_d3d11vpp.c` lacks `d3d11_helpers.c` and the macro
  `HAVE_DXGI_DEBUG_D3D11` (patch 2 and `-Dc_args=-DHAVE_DXGI_DEBUG_D3D11=1`).
- The Direct3D 11 renderer needs shaderc and SPIRV-Cross: mpv generates its shaders in GLSL while playing and
  translates them (GLSL -> SPIR-V -> HLSL; Windows' own compiler does the last step). They are built static by
  `build-shaders-win.cmd`. There is no pkg-config here, so `patches/mpv/bt-shaders` (a small Meson subproject
  plus wrap, copied into `mpv-0.42.0/subprojects` by the build script) declares them under the names mpv and
  libplacebo ask for. mpv-2.dll grew from 30.6 to 39.8 MB.
- Meson names the import library of both mpv.exe and mpv-2.dll `mpv.lib`; the exe's wins. `scripts/make-implib.py`
  writes `mpv-2.lib` from the DLL's export table (54 exports).
- Configure runs with `--wrap-mode=nodownload`: with `forcefallback` Meson fetched ICU (HarfBuzz) and libpng
  (libass) on its own. Both are disabled and not in the build.

## Checks (2026-12-11, this PC)

| Check | Result |
|---|---|
| `curl.exe` (libcurl 8.24.0, mbedTLS 4.3.0) to `https://www.youtube.com/generate_204` | 204, TLS 1.3 |
| Same, wrong-host and self-signed certificate test sites | refused |
| Same, expired-certificate test site | not tested (site timed out) |
| mpv: Windows WAV through WASAPI | plays |
| mpv: 2 MiB of itag 298 (H.264 720p60) fetched by `accept.mjs --save-media`, software decode | decodes |
| Same, `--hwdec=d3d11va-copy` | decodes with hardware decoding |
| Same, `--vo=gpu --gpu-api=opengl` window | opens |

mbedTLS does not read the Windows certificate store; the test used the Windows roots exported to a PEM file.
The app has to ship a CA bundle. Sizes: `curl.exe` 1.5 MB, `mpv-2.dll` 30.6 MB (FFmpeg untrimmed).
Not tested: libmpv's render API and stream callbacks from our own code; VP9, AV1 (no dav1d), Opus, AAC.

## AV1 (decided 2026-12-11)

Hardware only. FFmpeg's native `av1` decoder is in the build and works only through a hardware decoder
(D3D11VA here; VA-API, V4L2, MediaCodec elsewhere). No software AV1: dav1d is not built and will not be added.
The format choice must offer AV1 only when the player layer reports a hardware AV1 decoder; otherwise VP9 or H.264.

Check on this PC: itag 398 (AV1 720p60) fetched by `btcli`; mpv tried `av1-d3d11va-copy` and the GPU refused
(no AV1 decoder in this hardware); software decoding fails as expected. The hardware path was therefore not
seen working.

## Video output in the desktop app (2026-12-11)

`app/desktop/src/videorenderer.cpp` has mpv draw into a texture on the Qt Quick window's own device, and the scene
graph shows that texture as it is: no copy and no flip.

- Direct3D 11 (Qt's default on Windows): `MPV_RENDER_API_TYPE_D3D11` on Qt's `ID3D11Device`. Hardware decoding is
  `d3d11va`, so decoded frames stay on the GPU. The first OpenGL version used `d3d11va-copy` (each frame copied to
  memory and uploaded again) and 606 MB private memory; with Direct3D 11 it is 521-542 MB.
- OpenGL (Qt's default on Linux; on Windows with `QSG_RHI_BACKEND=opengl`): mpv draws into an FBO texture. mpv
  expects default GL state, so `QQuickOpenGLUtils::resetOpenGLState()` runs first; without it the colour planes came
  out empty (green picture) because the state Qt leaves set breaks mpv's intermediate passes.

Checked on this PC (Radeon RX 550), aqz-KE-bpKQ, 1080p60 H.264 + Opus: correct orientation and colours on both;
start at a link's `t=`; seek by clicking the timeline (to 25% and 90%); pause holds the position; volume; the
window closes in 270 ms without a crash record. Clicks were posted to the app window's message queue.

## Pages like youtube.com (2026-12-11)

The desktop app shows the web client's pages: search results as a list with infinite scroll, the watch page (player, title, channel with avatar and subscribers, likes, description that opens, related videos on the right or below on a narrow window, also with infinite scroll), and the home page, which logged out is YouTube's own "Try searching to get started" message. QML files: `Main.qml`, `SearchBar.qml`, `SearchRow.qml`, `VideoCard.qml`, `WatchView.qml`, `RelatedRow.qml`, `Thumbnail.qml`, `RoundedImage.qml`, `Theme.qml`.

- The app uses Qt's Basic control style (set in `main.cpp`): the native Windows style ignores custom backgrounds.
- Web thumbnails (`hq720.jpg?sqp=...`) are WebP, about 15 KB against 88 KB for the same picture as JPEG, so the app ships `qwebp.dll`. Avatars are JPEG/PNG.
- Checked in the app: search "blender open movie" and "big buck bunny" with thumbnails and avatars, scroll to page 2, open a result (Spring played, watch page complete, related videos shown).

## Home page (2026-12-11)

The home page is the web feed: topic chips above a grid of cards (avatar, title, channel, views and age), infinite scroll, the chip's own videos on a click. The player sends YouTube's viewing reports as it plays: start once the picture moves, then watch time every 30 s, on pause, on a seek, and as final when the video is left or ends. That is what makes the logged-out home a feed (see notes-core.md).

## Channel page (2026-12-11)

`ChannelView.qml` lays out the channel as youtube.com does: banner, avatar, name, handle / subscribers / video count, a description that opens on a click, tabs, then shelves (Home: the featured video, then rows of cards) or a grid with sort chips (Videos, Live) and infinite scroll. Channel names and avatars on cards and search rows, and the channel row on the watch page, open it. Going back to the watch page starts the video again.

## Comments, playlists, Shorts and live (2026-12-11)

- **Sections.** `Sections.qml` lays out any list in page order: the page's own results as a grid (rows on the search page), Shorts shelves as a row of tall cards, titled shelves as a row of cards, a channel's featured video. Home, search and channel pages all use it. `VideoList` gives every item a section of the whole list, so sections continue across appended pages; cards are `VideoCard`, `ShortCard` or `PlaylistCard`, chosen by the item's type.
- **Comments** under the description, loaded once the reader scrolls toward them: count, Top / Newest, one row per comment (`CommentRow.qml`, `CommentBody.qml`) with avatar, age, text with "Read more", likes, the creator's heart, and replies that open in place with "Show more replies". More comments load at the end of the page.
- **Playlists.** `PlaylistView.qml`: the playlist's card (picture, title, owner, counts, Play all, description) beside its numbered videos. Watching from a playlist shows the panel above the related videos (title, owner, position, entries with the current one marked), and the next entry starts when a video ends (the player's `ended` signal, from mpv's `eof-reached`).
- **Shorts.** `ShortsView.qml` plays one Short at a time, tall and looping, with its title, channel and likes; the wheel, the arrow keys or the buttons go to the previous or next Short of the shelf it was opened from.
- **Live.** The player streams HLS through the core (`bt://<n>/live`); there is no timeline, and "LIVE" replaces the time.
- Page Up / Page Down scroll the page, as in a browser.

Checked in the app (logged out, input posted to the window): search results with playlist cards; a channel's Home shelves, Shorts tab (grid, sort chips) and Playlists tab; a Short playing (d3d11va) and Down going to the next; the playlist page; a video opened from it with the panel at 3 / 21; comments with replies and Newest; the next entry (4 / 21) starting at the end of a video. A live broadcast played in the app earlier; the "LIVE" label itself was not seen, because the window was closed before that check.

## Icon (2026-12-11)

A cube with a play sign on its face, chosen from four drafts. The source is `app/icons/boxtube.svg`, flat polygons only. `python -I scripts/make-icons.py` draws it into `app/icons/png/boxtube-<N>.png` (16 to 512 px) and `app/icons/boxtube.ico` (16 to 256 px, PNG entries); it needs no libraries and takes about 10 s. The outputs are committed, so a build does not run it.

- Windows: `app/desktop/boxtube.rc` puts the .ico into boxtube.exe (Explorer, shortcuts). `main.cpp` sets the window icon from the PNGs, which the title bar, taskbar and Alt+Tab use. Checked: the .exe's icon, and the window's 24 px and 48 px icons read back with `WM_GETICON`.
- The header shows the logo before the name.
- Linux: `app/icons/boxtube.desktop` and the hicolor PNGs and SVG, installed by `cmake --install`; `setDesktopFileName("boxtube")` ties the window to the menu entry.

## Cost against Chrome with youtube.com (2026-12-11)

`scripts/bench/compare.ps1 -Client boxtube|chrome|chrome-h264 -Page watch|home` sums CPU time, private bytes, working set, GPU engine use and GPU memory over the client's whole process tree, with both windows at 1600x1000. Chrome is a separate instance with a fresh profile (`scripts/bench/chrome-yt.mjs`, DevTools pipe), asked for 1080p; `chrome-h264` hides VP9 and AV1 from the page as h264ify does. Both ran muted (Chrome `--mute-audio`, BoxTube's mpv `mute`); muting is no longer used, because the user then lost the sound of their own Chromium streams. Video aqz-KE-bpKQ (1080p60). This PC: Xeon E5-2697A v4 (32 threads), Radeon RX 550 (hardware H.264, no VP9 or AV1), 2560x1440. Raw lines: `results/2026-12-11/bench-desktop.jsonl`.

| | CPU (% of one core) | Private MB | Working set MB | GPU 3D % | GPU video decode % | GPU memory MB | Processes |
|---|---|---|---|---|---|---|---|
| BoxTube, playing H.264 1080p60 (2 runs of 60 s) | 15.2-15.6 | 729 | 391-397 | 32-50 | 16-17 | 244-250 | 1 |
| Chrome, playing AV1 1080p60 in software (15 s, 56 frames/s, 2 dropped) | 142 | 810 | 1091 | 26 | 0 | 117 | 15 |
| Chrome, H.264 1080p60 | no valid run | 756-787 | 953-1024 | | 10-24 | 132-157 | 11-15 |
| BoxTube, home page (45 s) | 0.0 | 286 | 172 | 0 | 0 | 157 | 1 |
| Chrome, home page (45 s) | 4.6 | 537 | 793 | 0.1 | 0 | 95 | 18 |

- Chrome's working set is summed over its processes and counts shared pages more than once; private bytes do not.
- Chrome picks AV1 here and decodes it in software (the GPU has no AV1 decoder); BoxTube's choice is hardware H.264.
- Only one Chrome playback run is valid. In the others YouTube stalled the automated Chrome (up to 80 s of buffering) or stopped it after 20-40 s with "Something went wrong. Refresh or try again later", so their CPU averages cover partly idle time and are left out; the memory figures were taken while the page was loaded and are kept. The runs were not repeated further to keep the request volume low. BoxTube played through every run.
- Open: BoxTube's private memory rises by about 440 MB from the home page to playback, and was 521-542 MB in the first player measurement (above); it uses more GPU 3D time and GPU memory than Chrome does for the same picture.

## Memory while playing (2026-12-12)

`scripts/bench/memmap.ps1 -Id <pid>` lists a process's committed memory by kind and its largest private allocations. BoxTube playing aqz-KE-bpKQ (H.264 1080p60, d3d11va) after 35 s, against the home page:

| | Private | Working set | Write-combined (graphics driver) | 15.81 MB heap chunks | Other private |
|---|---|---|---|---|---|
| Home page | 296 MB | 179 MB | 128 MB | 2 | about 136 MB |
| Playing | 716 MB | 388 MB | 350 MB | 14 (221 MB) | 118 MB |

- Write-combined blocks (protection 0x404, 32 MB chunks) are the graphics driver's allocations: buffers the CPU fills and the GPU reads. The 15.81 MB read-write chunks are heap segments; part of them is mpv's demuxer cache. Our own code (pages, core, thumbnails) is in "other private" and does not grow with playback.
- 363 MB of mapped files: 146 font files (353 MB) that DirectWrite maps when Qt registers every installed family at start-up (the CJK fonts are simply the largest). They are read-only file views, shared and outside the commit charge, and only 6 MB of them is resident (`memmap.ps1` counts resident pages with `QueryWorkingSetEx`). Nothing to fix.

Settings tried one at a time (a temporary `BT_MPV_OPTS` hook in a local build, not committed), private / working set / write-combined in MB:

| mpv setting | Private | Working set | Write-combined | Chunks |
|---|---|---|---|---|
| none (64 MiB ahead, 16 MiB behind) | 716 | 388 | 350 | 14 |
| `demuxer-max-bytes=8MiB`, `demuxer-max-back-bytes=1MiB` | 603 | 286 | 340 | 8 |
| `demuxer-max-bytes=16MiB`, `demuxer-max-back-bytes=4MiB` | 623 | 306 | 341 | 9 |
| `profile=fast` | 640 | 379 | 282 | 14 |
| `profile=fast` and the 8 MiB / 1 MiB cache | 540 | 284 | 278 | 7 |
| `hwdec=no` (software decoding) | 653 | 501 | 182 | 19 |
| `hwdec=d3d11va-copy` | 715 | 405 | 335 | 14 |
| `fbo-format=rgba8` / `hwdec-extra-frames=0` / `vd-lavc-threads=1` | 670 / 666 / 690 | 376 / 373 / 376 | 316 / 314 / 335 | 14 |

Differences of 20-50 MB are within run-to-run noise. With `compare.ps1` (45 s each, mpv `volume=0`), `profile=fast` plus the small cache kept GPU 3D use at about 30% (31.5 against 30.2) and CPU at 14-18% of a core, and lowered GPU memory from 240 to 179 MB. The GPU 3D load therefore does not come from mpv's scalers. Hardware decoding itself costs about 170 MB of write-combined driver memory, which mpv's options do not change.

## How much of the video cost is Qt's (2026-12-12)

The standalone `mpv.exe` of the build played the same stream without Qt: the first 40 MB of itag 299 (H.264 1080p60) saved with `btcli aqz-KE-bpKQ --itag 299 --mb 40 --out build/work/bbb-299.mp4`, looped, in a 1126x663 window (the size of BoxTube's player in a 1600x1000 window), sound off with mpv's `volume=0`; `compare.ps1 -Client mpv`, 45 s each.

| | CPU (% of one core) | GPU 3D % | GPU video decode % | Private MB | GPU memory MB |
|---|---|---|---|---|---|
| BoxTube (Qt + libmpv render API, `vo=gpu` renderer) | 14-18 | 30-31 | 16-22 | 706 | 240 |
| mpv `--vo=gpu --gpu-api=d3d11 --hwdec=d3d11va` | 7.6 | 29.5 | 15.8 | 274 | 153 |
| mpv `--vo=gpu-next` (same options) | 7.0 | 24.4 | 17.2 | 268 | 146 |
| mpv `--vo=gpu --profile=fast` | 6.3 | 28.4 | 25.9 | 196 | 83 |
| mpv `--vo=gpu --gpu-api=opengl --hwdec=auto` | 49.1 | 27.2 | 16.9 | 434 | 189 |

- Qt adds about 1-2 points of GPU 3D load: the load is mpv drawing the video. The newer `gpu-next` renderer is about 5 points lower.
- BoxTube costs 6-10 points more CPU than mpv on a local file. That covers Qt's scene graph and the streaming itself (the core's downloads through `bt://`, which a local file does not need).
- OpenGL on Windows: mpv found no way to hand D3D11 decoder frames to OpenGL here ("Could not create device") and fell back to `d3d11va-copy`, every frame copied to memory and uploaded again: six times the CPU and 160 MB more private memory, the same GPU 3D load. Qt's OpenGL backend (`QSG_RHI_BACKEND=opengl`) gets the same copy, which is what the first player version measured (606 MB private). On Windows, Direct3D 11 stays. OpenGL (EGL with VA-API or V4L2 zero-copy) remains the path for Linux and the TV client.
- GPU utilisation percentages are read at whatever clock the card runs at; a lightly loaded card clocks down, so 30% is not 30% of its full capacity.

## Account in the desktop app (2026-12-12)

- `Account` (`src/account.cpp`, a QML singleton): `signIn()` asks the core for a code and polls on a worker thread until the person approves it (a stop flag ends the wait on Cancel); `signOut()`; `name`, `handle`, `photo` from `bt_account_info`. `accountChanged` reloads the home page.
- Header, `qml/AccountButton.qml`: logged out a "Sign in" button that opens a panel with google.com/device and the code (both selectable for copying); signed in the account's picture with a menu (name and address, Subscriptions, Sign out), and a Subscriptions button beside it.
- Subscriptions page: `VideoList::subscriptions()` (`bt_subscriptions`), the feed as one grid with endless scrolling. Home page while signed in: the account's TV home, as titled shelves (Recommended, Recently uploaded, topics), with no topic chips.
- `BOXTUBE_DATA` points the app at another data folder; used to check the logged-out header and the sign-in panel (one code requested, then cancelled) without signing the real profile out.
- Checked in the app: signed-in home with shelves, Subscriptions page, account menu, logged-out "Sign in", sign-in panel and Cancel. Not checked: approving a code from the app itself (the core's sign-in was approved through `btcli`), and Sign out (it would revoke the token in use).

## Player settings menu (2026-12-12)

- Gear button in the control bar: Quality (Auto, or a height this machine plays; the choice is kept for later videos in the session), Audio track (videos YouTube has dubbed; each video starts in its original), Subtitles, Playback speed (0.25-2). A CC button beside it turns subtitles on and off.
- A quality or audio change reopens the streams of the same resolved video at the current position (`PlayerItem::reselect`, `Playing::own` shared); the viewing report and the pause state carry on.
- Subtitles: the core lists the player response's caption tracks (`s` lines; `bt_video_caption*`) with their address asking for WebVTT, and `bt_caption_fetch` downloads one; no PO token was needed (tv_simply, 2026-12-12). mpv takes the text as `memory://` with `sub-add`, again after every reload. The CC button (`toggleSubtitles`) turns them on in the language used last (kept when turned off), else Windows' display language, else the language spoken in the video (its automatic track), written tracks before automatic ones; taking the first track instead gave Arabic on a video with alphabetical tracks. While subtitles are on, later videos start with them in that language. While the controls show, `sub-margin-y` lifts the subtitles above the bar.
- Checked in the app: the menu, 1080p60 -> 480p at the same position, automatic English subtitles on Big Buck Bunny, the next video starting with English subtitles, the audio track list on a dubbed video. Not checked: choosing another audio language, playback speed.

## Adaptive quality, AV1 in software, fullscreen (2026-12-12)

- dav1d 1.5.5 (VideoLAN, sha256 ca96b1d0...bf9e, BSD) is built into libmpv: `patches/mpv/dav1d.wrap`, `scripts\build-mpv-win.cmd wipe` (a new subproject's options need a fresh setup). AV1 decoding alone, Big Buck Bunny, this Xeon E5-2697A v4: 1440p60 361 fps on 4 threads / 635 on all; 2160p60 143 / 385.
- Ladder (`formats.cpp` `buildLadder`): one format per height; highest frame rate, then hardware (AV1, VP9, H.264), then AV1 in software, then VP9 in software; 8-bit only. Here: H.264 up to 1080p60, AV1 above.
- Size cap: the lowest quality whose picture is at least the player's size (never enlarged). Window 1389x781 px: 1080p60; fullscreen 3840x2160: 2160p60. (A 12% enlargement allowance first picked 720p in the window: dropped.)
- `Abr` (`abr.h`): speed from the media streams' own download time (`bt_stream_stats`, counted as bytes arrive), fast/slow averages, the lower one; buffer = mpv's demuxer-cache-duration; dropped = frame-drop-count + decoder-frame-drop-count. Rules and thresholds are in the header. Measurements in the first 8 s after a load, 6 s after a seek, 3 s around a stall or a resize are not judged.
- Switching reloads the video at the position (the audio stream is reopened too): the picture holds under a second at normal speed. Not seamless.
- The core hands a chunk's bytes to the reader as they arrive (was: whole megabyte first). At 1.5 Mbps a switch took about 20 s to show a picture before this.
- Measured (test hooks below): at 1.5 Mbps from the start, 1080p60 stalled, speed 644 kbps, straight to 480p; limit lifted: 480p -> 1080p60 at 6 Mbps, -> 2160p60 at 43 Mbps. As a 4K player in a window: 2160p60 AV1 dropped 12-20% (decoding plus sending 4K frames to the RX 550), -> 1440p60 with no drops; 2160p retried after 60 s, failed, barred 120 s. Real fullscreen on the 4K screen: 2160p60 5%, 1440p60 6%, 1080p60 H.264 about 3% (stays: under the 5% threshold), 720p60 none.
- False alarms found and fixed: 16 frames dropped as playback starts; frames dropped as playback catches up after a stall; 6 frames dropped when going fullscreen; one bar at a time let a failed 2160p be retried as soon as 1440p failed.
- "Packet corrupt" / "Invalid NAL unit size" in the log right after a switch come from the old file as its streams are cancelled; the stream bytes were checked against plain range requests (`btcli <id> --itag N --mb 6 --stream-test`, also at 4 Mbps): no difference.
- Fullscreen: button at the right of the control bar, double click on the picture, F once the picture was clicked (focus), Esc or F to leave; the pointer hides with the controls.
- Test hooks: `BT_TEST_RATE_FILE` (core: a file with a speed limit in kbit/s, read every second), `BOXTUBE_TEST_PLAYER=3840x2160` (app: the player's size), `BOXTUBE_ABR_LOG=1` (app: each second's measurements). Stream details (settings menu) show the speed and the seconds buffered.
- Not checked: double click into fullscreen (the test posts single clicks); a real busy machine (compiling) rather than a large picture; a real slow network rather than the hook.

## Account features: history, Watch later, playlists, like, subscribe (2026-12-12)

- Only the full TV client (TVHTML5) takes the account's token, so all of this goes through it (`core/js/tv.js`).
- History: signed in, a video resolves through `tv_samsung` (TVHTML5) instead of `tv_simply`, and its viewing reports carry the token (`authorization`). Big Buck Bunny resolved and reported with `btcli aqz-KE-bpKQ --report` was at the top of the account's history 20 s later ("watched 10%"); a video opened in the app showed there too. A signed-in TVHTML5 player request without the player's signature timestamp answers "The page needs to be reloaded".
- Lists: `bt_history` (browse FEhistory), `bt_my_playlists` (FEplaylist_aggregation: Watch later, Liked videos, the account's own), `bt_my_playlist` (VL<id>; the tiles there have no content type; an empty one has a genericPromoRenderer "No videos in this playlist yet"). btcli: `history`, `myplaylists`, `myplaylist <id>`.
- State: `bt_video_account` (TV `next`: likeButtonRenderer.likeStatus, subscribeButtonRenderer.subscribed). btcli `state <videoId>`.
- Actions: `bt_account_act`: like/like, like/dislike, like/removelike ({target:{videoId}}), subscription/subscribe and unsubscribe ({channelIds}), browse/edit_playlist on WL (ACTION_ADD_VIDEO; removing takes the entry's setVideoId from the Watch later tile's playlistEditEndpoint: ACTION_REMOVE_VIDEO_BY_VIDEO_ID answers 403 PERMISSION_DENIED). btcli `act <action> <id>`. Tried on Big Buck Bunny with the person's consent, each undone: like, remove like, subscribe to Blender, unsubscribe, Watch later add and remove all took effect (Liked videos, the subscriptions feed, Watch later showed them). The `next` state lags: read right after a change it still shows the old one; 8 s later the new one. Dislike tried later on Blender Studio's "2008 - Big Buck Bunny" (brLbwajyGNI), with consent: neither -> disliked -> neither.
- App: account menu (Subscriptions, History, Watch later, Liked videos, Playlists, Sign out); one page for the account's lists, the account's playlists open there (private ones cannot open as web pages); watch page: Subscribe / Subscribed, like and dislike, Watch later (button "🕒 Watch later", then "✓ In Watch later"), shown once the state is read, changed at once and put back with "Not changed: <reason>" if YouTube refuses.
- Playlists for a video (2026-12-12, later): `bt_video_playlists` (TV `playlist/get_add_to_playlist`: each playlistAddToOptionRenderer has the id, title, privacy and containsSelectedVideos ALL/NONE; Liked videos is not among them). The watch page's button is now "＋ Add to playlist" / "✓ In playlist" with a menu: the playlists with tick boxes (a click adds or removes) and who can see each ("Private", "Unlisted", "Public", written out: a padlock read as "locked") and "New playlist" (a name; private; `playlist/create` with the video). The menu's remove command (ACTION_REMOVE_VIDEO_BY_VIDEO_ID) is the one refused with 403; removing still goes by the entry's setVideoId, now for any playlist (first page of it only). `playlist_delete` (`playlist/delete`, own PL... playlists) exists in the core and btcli for clean-up, with no button. Checked in the app: the menu with Watch later's tick read from YouTube; adding and removing Big Buck Bunny from the menu (Watch later empty afterwards, as before); the New playlist form. Creating (with consent) was refused twice, with and without a video: 400 FAILED_PRECONDITION; accounts_list says hasChannel false, and YouTube creates playlists only for accounts with a channel, so creating is untested; nothing was created. The app now reads hasChannel with the account (`bt_account_has_channel`) and, without a channel, shows "New playlists need a YouTube channel on this account" in place of New playlist; the menu keeps 12 px inside the window (Popup margins), as the form ran off the bottom of a maximized window.

## Wheel scrolling (2026-12-12)

- Measured on the home page (contentY, Qt's scaled units; the window is at DPR 1.5 on the 144-DPI screen): Qt's Flickable moved 70 units a notch (105 screen pixels) in a 150 ms glide, and three quick notches were three separate 70-unit steps. Chrome moves 100 units (150 screen pixels at 150%).
- `WheelScroll.qml` over every scrolling page (home, search, watch, channel, playlist, the account's lists): a notch moves Windows' lines per notch x 100/3 units (100 here) in a 100-120 ms glide toward a goal that further notches push on (three quick notches: 300 units). Touchpads giving pixel distances and fractions of a notch move at once; Ctrl+wheel and sideways wheels pass through, and so do clicks (a card opened the watch page).
- Correction: an earlier note took the app to draw at DPR 1; it draws at 1.5 (the logged sizes were in scaled units).

## Keys, saved settings, dark theme (2026-12-12)

- Watch page keys (Qt `Shortcut`s; a text field being typed in keeps its keys): Space/K pause, J/L 10 s, Left/Right 5 s, Up/Down volume 5, M mute, F fullscreen, C subtitles, Home/End, 0-9 a tenth of the video, comma/period a frame back/on while paused (mpv `frame-back-step`/`frame-step`), < and > speed (shown on the picture for 1 s). A key shows the control bar for 2 s. Each key has one spelling: Qt matches Shift+period as ">", "Shift+>" and "Shift+." alike, and a press matching two shortcuts is dropped as ambiguous, which is why "<"/">" listed with "Shift+,"/"Shift+." did nothing. A mute button (speaker) sits left of the volume slider. Shortcuts fire only in the focused window, so posted keys to a background test window do nothing; the user checked all keys by hand.
- Settings kept between runs: `<data>/BoxTube/BoxTube.ini` (QSettings INI, set in main.cpp, so the BOXTUBE_DATA test profile keeps its own). [player] volume, muted, quality (a height; 0 Auto), subtitleLanguage, subtitles (wanted on later videos), speed, streamDetails; [window] place, size, maximized (only restored on a screen that still holds it); [appearance] mode. Checked: the file is written, and the window came back where it was closed.
- Appearance: the "⋮" header button, "Use device theme" (default) / Dark / Light. `Qt.styleHints.colorScheme` is set (undefined for the device's), Theme's colours follow it (youtube.com's dark greys), and the controls take the theme through the window palette. Checked on the watch and home pages. The window frame gets DWMWA_USE_IMMERSIVE_DARK_MODE (read back as 1), but Windows 10 only redraws the title bar on the window's next activation, so a background window keeps a light bar until then.

## TV sections on the signed-in home (2026-12-13)

- Looked at SmartTube (MediaServiceCore, shallow clones in build/research, read only): signed in it uses the TV client for everything, with the same TV token; its home is the same TV "default" page; its extra menu entries are TV pages: FEtopics_music/gaming/news/sports/live/movies, Shorts and a channel list from FEsubscriptions, FEkids_home, FEmy_videos. The web client only logged out (Trending, a Shorts feed).
- The official TV app's own menu for the account (TVHTML5 `guide`): Search, Home (FEtopics: about the same shelves as "default", no chips), Shorts, Subscriptions, Library, Music, Gaming, News, Sports, Podcasts, Settings. youtube.com's personal chips exist only on the signed-in website.
- Signed-in home now carries chips Home, Music, Gaming, News, Sports, Live, Podcasts (tv.js: "h" lines with "tv:topic:<FEtopics_...>" tokens; the topic pages are personal inside: "Artist mixes for you", "Gameplay for you to unwind"). Checked in the app: Home, Music (artist mixes as playlists), Podcasts.
- Channels left out: the TV subscriptions page gives each channel only as a filter tab (FEsubscriptions + params, no channel id, the one channel listed twice); a list would need a request per channel.

## Web sign-in through the person's own browser (2026-12-13)

For youtube.com's own signed-in home (personal chips such as "Electric vehicles", "Uplifting Trance", "Watched",
"New to you"), which the TV token cannot give. Behaviour learnt from Grayjay's YouTube plugin (AGPL: read only,
nothing copied): youtube.com's cookies plus the SAPISIDHASH authorization header on WEB requests, x-goog-authuser 0,
home = FEwhat_to_watch, cookie renewal through accounts.youtube.com RotateCookies.

- `bt_web_signin` / `btcli websignin` (core/src/bt_chrome.cpp): opens the default browser if it is Chrome, Edge,
  Brave or Vivaldi (else the first installed), with an empty profile of its own, on Google's sign-in page.
- First try drove the window over `--remote-debugging-pipe` while signing in: Google refused, "This browser or app
  may not be secure". Now the window is plain (nothing attached); the person signs in and closes it, then the same
  profile is opened `--headless` with the pipe, `Storage.getCookies` is read, and the profile is deleted.
- A relative `--user-data-dir` made Chrome hand the page to the already running Chrome: the path must be absolute.
- The youtube.com cookies and the browser's User-Agent are saved DPAPI-encrypted (`web-account.bin`). web.js sends
  them (session.js `webHttp`) with a SAPISIDHASH computed per request (own SHA-1, checked against Node's), and saves
  any cookie YouTube changes in its answers. The anonymous visitor id is left out while signed in.
- Checked: `btcli home` signed in gave 42 videos with 21 personal chips; chip "Electric vehicles" gave 24 videos.
- Not done yet: RotateCookies renewal (only cookies YouTube sets on answers are kept), a sign-in entry in the app,
  Firefox (it has no DevTools pipe).

## Our own player instead of mpv (2026-12-30)

- `app/native-win` (Direct3D 11, WASAPI) with `app/player` (reader, decoders, playback speed) is the only player on Windows;
  `playeritem_native.cpp` ties it to the app (on Linux too).
- The picture is a layer of its own under Qt's (DirectComposition), H.264, VP9 and AV1 by the graphics card or in software
  (FFmpeg, dav1d), 8 and 10 bits.
- HDR (PQ and HLG, BT.2020): on a screen with "Use HDR" on in Windows (`screen.cpp`) the layer is 10-bit PQ, the brightest parts
  bent down to what the screen says it can show (BT.2390); on any other the same shader fits the picture to white at 203 cd/m2 and
  BT.709. The menu offers HDR where the graphics card decodes 10-bit VP9 or AV1. Checked on a PC without an HDR screen and
  without such a card: 88 colours against figures worked out separately, the fitted picture by eye beside YouTube's ordinary
  version, and with `BOXTUBE_TEST_SCREEN=2160x3.0` (taken as an HDR screen, three times white) that Windows accepts the HDR
  layer. Not seen on an HDR screen yet, and 10-bit decoding by the card not tried.
- FFmpeg, dav1d and zlib are still built from `third_party/mpv-0.42.0/subprojects`, where they were unpacked for mpv, and with
  `scripts/mpv-clang-cl.ini`. mpv's own source beside them is not used.
- Taken from mpv: parts of `sound.cpp` (LGPL 2.1+) and of `tempo.cpp` (Chromium's, BSD); the notices ship with the app
  (`packaging/windows/code-from-mpv-and-Chromium.txt`).
- Test: `boxtube_native --test video.mp4 audio.m4a` (36 steps) and `--test --live broadcast.ts video.mp4` (11), built by
  `scripts/build-native-win.cmd`.

## Linux: our own player, Wayland only (2026-12-30)

- `scripts/fetch-deps-linux.sh` (QuickJS-NG 0.18.0, the only thing not taken from the system), then `scripts/build-desktop-linux.sh`;
  `cmake --install build/desktop-linux --prefix <prefix>` puts the scripts in `share/boxtube`, and an installed app keeps its data in
  `~/.local/share/BoxTube`. The system's FFmpeg, curl, dav1d, PipeWire, libva, libdrm, Wayland, EGL, SQLite, OpenSSL,
  libsecret and Qt (Widgets, Svg, DBus, private headers), and its certificates: `cacert.pem` is not used here.
- No X11 and no mpv: without a Wayland session the app says so and ends.
- `app/native-linux` has the interface of `app/native-win`. The picture is a `wl_subsurface` under Qt's own surface, which has a hole there;
  it goes on top when it fills the window and nothing covers it. Drawn with OpenGL ES; VA-API pictures are used where they are (DRM PRIME),
  software ones uploaded. Timed by the compositor's presentation times. HDR goes out as PQ/BT.2020 where the compositor takes it and the
  screen can show it, and is fitted to an ordinary screen otherwise.
- No more than two pictures wait to be shown. A third would make Mesa wait for a buffer inside `eglSwapBuffers`, and with it the player's
  thread, for as long as the compositor has none to give back.
- The system's FFmpeg lacks `patches/ffmpeg/mov-seek-last-fragment.py`. The tests' steps past the end pass without it.
- Qt gives a screen's scale only as a whole number on Wayland (2 for 1.5); the window's is the true one, and is what quality goes by.
- Icons: `app/icons/symbols`, from Lucide 1.8.0 (ISC), named by their characters in Windows' icon font, which Linux does not have.
- Test window: `scripts/build-native-linux.sh`, then `build/native-linux/boxtube_native --test [--mute] video.mp4 audio.m4a`; `--colours` checks
  the shader against the standards' formulas. In a KWin drawn nowhere: `kwin_wayland --virtual --width 3840 --height 2160 --socket x`.
  Its `--scale` was not applied here; `kscreen-doctor output.Virtual-0.scale.1.5` in it was. Give each its own `XDG_CACHE_HOME`: several
  starting at once wait for each other's lock on the service cache, seconds during which nothing is shown.
- Not tried: VP9 and AV1 decoded by the graphics card, a real HDR screen (this PC, an RX 550, has neither), and other desktops than KDE.
- The package: `packaging/arch/PKGBUILD` (`makepkg -si` there), `boxtube-git` from the main branch, with the system's libraries only:
  `-DBT_SYSTEM_QUICKJS=ON` takes the installed QuickJS-NG, Arch's being newer than the version pinned here. Tried with its 0.19.0:
  playback, a live broadcast, PO tokens, search, comments, channels and an MP3 download. Qt's private interfaces are used: to be built again after each Qt 6.x.
- The web sign-in is macOS's (`core/src/bt_chrome_posix.cpp`). Chrome, Chromium, Edge, Brave or Vivaldi, the default one first; not from
  Flatpak or Snap, which are closed off from the pipes and the profile's folder. A browser ends with its last window here, so its running is
  watched, not its windows. With a real account the window did not close by itself at first: the cookie file is written only every 30 s, and
  perhaps never named LOGIN_INFO. Now the history file tells too (every 10 s): YouTube's home is reached only when signed in; without, the
  address between ends on youtube.com/oops. That is in the shared file, so also on macOS, not tried there. `--password-store=basic`: no key of the short-lived profile in the person's keyring.
- Sign-in files can be sealed as on macOS (`bt_seal_linux.cpp`, OpenSSL), with a key in the keyring over `org.freedesktop.secrets`. To try it
  without one's own wallet: `ksecretd --pam-login <pipe> <socket>` with `PAM_KWALLET5_LOGIN` set, in a D-Bus session and home of its own.
- Logs, crashes and "Save logs...": `diagnostics_linux.cpp`, in `<data>/logs`. After a crash, the next start puts systemd's report (every
  thread) beside the log, where `coredumpctl` is there. `BOXTUBE_TEST_CRASH=segv|thread|abort` tries it.
- The screen stays on while a video plays in sight (`zwp_idle_inhibit_manager_v1`), not while it is paused.
- File dialogs: Plasma gives its own only to a `QApplication`; GNOME's come from Qt's GTK theme, those of other desktops from the portal.
  Qt's plain one, otherwise shown, leaves the suggested name out.
- Tabs in the title bar are on Windows only, as on macOS.
