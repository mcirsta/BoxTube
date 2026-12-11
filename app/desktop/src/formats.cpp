#include "formats.h"
#include <cstring>
#ifdef _WIN32
#include <d3d11.h>
#include <initguid.h>
#endif

#ifdef _WIN32
// Profiles from d3d11.h, spelled out in case the SDK headers predate them.
DEFINE_GUID(BT_PROFILE_AV1_VLD_PROFILE0, 0xb8be4ccb, 0xcf53, 0x46ba, 0x8d, 0x59, 0xd6, 0xb8, 0xa6, 0xda, 0x5d, 0x2a);
DEFINE_GUID(BT_PROFILE_VP9_VLD_PROFILE0, 0x463707f8, 0xa1d0, 0x4585, 0x87, 0x6d, 0x83, 0xaa, 0x6d, 0x60, 0xb8, 0x9e);

static bool hasProfile(ID3D11VideoDevice* vd, const GUID& want) {
  const UINT n = vd->GetVideoDecoderProfileCount();
  for (UINT i = 0; i < n; i++) {
    GUID g;
    if (FAILED(vd->GetVideoDecoderProfile(i, &g)) || g != want) continue;
    BOOL ok = FALSE;
    return SUCCEEDED(vd->CheckVideoDecoderFormat(&want, DXGI_FORMAT_NV12, &ok)) && ok;
  }
  return false;
}
#endif

DecodeCaps probeDecodeCaps(int screenPixelHeight) {
  DecodeCaps c;
  c.maxHeight = screenPixelHeight < 720 ? 720 : screenPixelHeight;
#ifdef _WIN32
  ID3D11Device* dev = nullptr;
  if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, nullptr))) {
    ID3D11VideoDevice* vd = nullptr;
    if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D11VideoDevice), (void**)&vd))) {
      c.av1Hardware = hasProfile(vd, BT_PROFILE_AV1_VLD_PROFILE0);
      c.vp9Hardware = hasProfile(vd, BT_PROFILE_VP9_VLD_PROFILE0);
      vd->Release();
    }
    dev->Release();
  }
#endif
  return c;
}

static bool starts(const char* s, const char* p) { return s && strncmp(s, p, strlen(p)) == 0; }

// Codec preference for a video format; 0 when this machine should not play it.
static int videoPref(const bt_format* f, const DecodeCaps& caps) {
  if (f->content_length <= 0 || strchr(f->codecs, ',') || f->height > caps.maxHeight) return 0;
  // AV1 and VP9 when decoded in hardware, then H.264, then VP9 in software (up to 1080p).
  if (starts(f->codecs, "av01")) return caps.av1Hardware ? 4 : 0;
  if (starts(f->codecs, "vp9") || starts(f->codecs, "vp09")) return caps.vp9Hardware ? 3 : f->height <= 1080 ? 1 : 0;
  if (starts(f->codecs, "avc1")) return 2;
  return 0;
}

int listQualities(const bt_video* v, const DecodeCaps& caps, QualityChoice* out, int max) {
  int n = 0;
  for (int i = 0; i < bt_video_format_count(v); i++) {
    const bt_format* f = bt_video_format(v, i);
    if (!starts(f->mime, "video/") || !videoPref(f, caps)) continue;
    int k = 0;
    while (k < n && out[k].height != f->height) k++;
    if (k < n) { if (f->fps > 30 && !strstr(out[k].label, "60") && f->quality[0]) out[k].label = f->quality; continue; }
    if (n == max) continue;
    out[n++] = {f->height, f->quality};
  }
  for (int a = 1; a < n; a++) for (int b = a; b > 0 && out[b].height > out[b - 1].height; b--) { QualityChoice t = out[b]; out[b] = out[b - 1]; out[b - 1] = t; }
  return n;
}

void chooseFormats(const bt_video* v, const DecodeCaps& caps, int& videoIndex, int& audioIndex, int height, const char* audioLanguage) {
  videoIndex = audioIndex = -1;
  long long bestScore = -1, bestAudio = -1;
  const int n = bt_video_format_count(v);
  // Videos dubbed by YouTube carry several audio tracks: the one asked for, else the original, else YouTube's default.
  int bestTrack = 4;
  bool byLanguage = false;
  for (int i = 0; i < n && audioLanguage && *audioLanguage; i++) { const bt_format* f = bt_video_format(v, i); if (starts(f->mime, "audio/") && f->content_length > 0 && !strcmp(f->audio_language, audioLanguage)) byLanguage = true; }
  for (int i = 0; i < n && !byLanguage; i++) { const bt_format* f = bt_video_format(v, i); if (starts(f->mime, "audio/") && f->content_length > 0) { const int t = f->audio_track == 0 ? 1 : f->audio_track; if (t < bestTrack) bestTrack = t; } }
  for (int i = 0; i < n; i++) {
    const bt_format* f = bt_video_format(v, i);
    if (f->content_length <= 0) continue;   // the combined 360p file has no size; the streams need one
    if (starts(f->mime, "video/")) {
      const int pref = videoPref(f, caps);
      if (!pref || (height > 0 && f->height > height)) continue;
      const long long score = (long long)f->height * 1000000 + (long long)f->fps * 1000 + pref;
      if (score > bestScore) { bestScore = score; videoIndex = i; }
    } else if (starts(f->mime, "audio/")) {
      // Stereo Opus, else AAC-LC; highest bitrate of the kind. The first of several equal entries wins.
      int pref;
      if (starts(f->codecs, "opus")) pref = 2;
      else if (starts(f->codecs, "mp4a.40.2")) pref = 1;
      else continue;
      if (f->audio_channels > 2) continue;
      if (byLanguage ? strcmp(f->audio_language, audioLanguage) != 0 : (f->audio_track == 0 ? 1 : f->audio_track) != bestTrack) continue;
      const long long score = (long long)pref * 100000000 + f->bitrate;
      if (score > bestAudio) { bestAudio = score; audioIndex = i; }
    }
  }
}
