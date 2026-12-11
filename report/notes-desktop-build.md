# Desktop build: third-party libraries (Windows x64)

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
node patches/mpv/apply-rc-codepage.mjs third_party/mpv-0.42.0
node patches/mpv/apply-d3d11-helpers.mjs third_party/mpv-0.42.0
scripts\vsenv.cmd x64 scripts\build-shaders-win.cmd     -> build\third_party\shaders-x64 (static shaderc, SPIRV-Cross)
scripts\vsenv.cmd x64 scripts\build-mpv-win.cmd         -> build\third_party\mpv-x64-build (mpv-2.dll, mpv-2.lib, mpv.exe)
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

A cube with a play sign on its face, chosen from four drafts. The source is `app/icons/boxtube.svg`, flat polygons only. `tools/node/node scripts/make-icons.mjs` draws it into `app/icons/png/boxtube-<N>.png` (16 to 512 px) and `app/icons/boxtube.ico` (16 to 256 px, PNG entries); it needs no libraries and takes about 10 s. The outputs are committed, so a build doesn't need Node.

- Windows: `app/desktop/boxtube.rc` puts the .ico into boxtube.exe (Explorer, shortcuts). `main.cpp` sets the window icon from the PNGs, which the title bar, taskbar and Alt+Tab use. Checked: the .exe's icon, and the window's 24 px and 48 px icons read back with `WM_GETICON`.
- The header shows the logo before the name.
- Linux: `app/icons/boxtube.desktop` and the hicolor PNGs and SVG, installed by `cmake --install`; `setDesktopFileName("boxtube")` ties the window to the menu entry. Not built on Linux yet.
