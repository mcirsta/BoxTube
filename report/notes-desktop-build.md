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
| Meson 1.12.1 | PyPI, into `tools/python` | |
| NASM 3.02 | nasm.us, into `tools/nasm` | |

Wraps `ffmpeg.wrap` and `libplacebo.wrap` are written by hand in `mpv-0.42.0/subprojects` (wrap-git, depth 1);
fetch with `python -I -m mesonbuild.mesonmain subprojects download -j 1` (the parallel fetch hits a lock error
on Windows).

## Build

```
scripts\vsenv.cmd x64 scripts\build-mbedtls-win.cmd     -> build\third_party\mbedtls-x64
scripts\vsenv.cmd x64 scripts\build-curl-win.cmd        -> build\third_party\curl-x64 (static libcurl, curl.exe)
node patches/mpv/apply-rc-codepage.mjs third_party/mpv-0.42.0
node patches/mpv/apply-d3d11-helpers.mjs third_party/mpv-0.42.0
scripts\vsenv.cmd x64 scripts\build-mpv-win.cmd         -> build\third_party\mpv-x64-build (mpv-2.dll, mpv.lib, mpv.exe)
```

mbedTLS and curl build with MSVC; mpv and its dependencies with clang-cl from the VS build tools
(`scripts/mpv-clang-cl.ini`). mpv configuration: OpenGL (render API, `gl-win32`), WASAPI, D3D11VA decoding;
no Vulkan, shaderc, D3D11 renderer, Lua, JavaScript. FFmpeg is built with its default component set (not
trimmed yet).

What had to be changed to build with this toolchain:

- HarfBuzz defaults to C++11, which the MSVC 14.51 standard library rejects: `-Dharfbuzz:cpp_std=c++17`.
- mpv passes `--codepage=65001` to the resource compiler; Microsoft `rc.exe` wants `/c65001` (patch 1).
- With `d3d-hwaccel` on and the D3D11 renderer off, `vf_d3d11vpp.c` lacks `d3d11_helpers.c` and the macro
  `HAVE_DXGI_DEBUG_D3D11` (patch 2 and `-Dc_args=-DHAVE_DXGI_DEBUG_D3D11=1`).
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
