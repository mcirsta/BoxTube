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

void chooseFormats(const bt_video* v, const DecodeCaps& caps, int& videoIndex, int& audioIndex) {
  videoIndex = audioIndex = -1;
  long long bestScore = -1, bestAudio = -1;
  const int n = bt_video_format_count(v);
  // Videos dubbed by YouTube carry several audio tracks: the original language is played, else YouTube's default.
  int bestTrack = 4;
  for (int i = 0; i < n; i++) { const bt_format* f = bt_video_format(v, i); if (starts(f->mime, "audio/") && f->content_length > 0) { const int t = f->audio_track == 0 ? 1 : f->audio_track; if (t < bestTrack) bestTrack = t; } }
  for (int i = 0; i < n; i++) {
    const bt_format* f = bt_video_format(v, i);
    if (f->content_length <= 0) continue;   // the combined 360p file has no size; the streams need one
    if (starts(f->mime, "video/")) {
      if (strchr(f->codecs, ',')) continue;  // combined audio+video
      if (f->height > caps.maxHeight) continue;
      // Codec preference: AV1 and VP9 when decoded in hardware, then H.264, then VP9 in software (up to 1080p).
      int pref;
      if (starts(f->codecs, "av01")) { if (!caps.av1Hardware) continue; pref = 4; }
      else if (starts(f->codecs, "vp9") || starts(f->codecs, "vp09")) { if (caps.vp9Hardware) pref = 3; else if (f->height <= 1080) pref = 1; else continue; }
      else if (starts(f->codecs, "avc1")) pref = 2;
      else continue;
      const long long score = (long long)f->height * 1000000 + (long long)f->fps * 1000 + pref;
      if (score > bestScore) { bestScore = score; videoIndex = i; }
    } else if (starts(f->mime, "audio/")) {
      // Stereo Opus, else AAC-LC; highest bitrate of the kind. The first of several equal entries wins.
      int pref;
      if (starts(f->codecs, "opus")) pref = 2;
      else if (starts(f->codecs, "mp4a.40.2")) pref = 1;
      else continue;
      if (f->audio_channels > 2) continue;
      if ((f->audio_track == 0 ? 1 : f->audio_track) != bestTrack) continue;
      const long long score = (long long)pref * 100000000 + f->bitrate;
      if (score > bestAudio) { bestAudio = score; audioIndex = i; }
    }
  }
}
