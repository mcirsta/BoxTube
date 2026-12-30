#include "formats.h"
#include <cstring>
#include <cstdlib>
#ifdef _WIN32
#include <d3d11.h>
#include <initguid.h>
#endif
#ifdef __APPLE__
#include "macos.h"
#endif
#ifdef __linux__
#include "glvideo.h"
#include "wayland.h"
#endif

#ifdef _WIN32
// Profiles from d3d11.h, spelled out in case the SDK headers predate them.
DEFINE_GUID(BT_PROFILE_AV1_VLD_PROFILE0, 0xb8be4ccb, 0xcf53, 0x46ba, 0x8d, 0x59, 0xd6, 0xb8, 0xa6, 0xda, 0x5d, 0x2a);
DEFINE_GUID(BT_PROFILE_VP9_VLD_PROFILE0, 0x463707f8, 0xa1d0, 0x4585, 0x87, 0x6d, 0x83, 0xaa, 0x6d, 0x60, 0xb8, 0x9e);
DEFINE_GUID(BT_PROFILE_VP9_VLD_10BIT_PROFILE2, 0xa4c749ef, 0x6ecf, 0x48aa, 0x84, 0x48, 0x50, 0xa7, 0xa1, 0x16, 0x5f, 0xf7);

static bool hasProfile(ID3D11VideoDevice* vd, const GUID& want, DXGI_FORMAT pictures = DXGI_FORMAT_NV12) {
  const UINT n = vd->GetVideoDecoderProfileCount();
  for (UINT i = 0; i < n; i++) {
    GUID g;
    if (FAILED(vd->GetVideoDecoderProfile(i, &g)) || g != want) continue;
    BOOL ok = FALSE;
    return SUCCEEDED(vd->CheckVideoDecoderFormat(&want, pictures, &ok)) && ok;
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
      c.vp9TenBitHardware = hasProfile(vd, BT_PROFILE_VP9_VLD_10BIT_PROFILE2, DXGI_FORMAT_P010);
      vd->Release();
    }
    dev->Release();
  }
  c.tenBit = true;
#endif
#ifdef __APPLE__
  c.av1Hardware = macDecodesAv1(); c.vp9Hardware = macDecodesVp9(); c.vp9TenBitHardware = macDecodesVp9TenBit(); c.tenBit = true;
#endif
#ifdef __linux__
  if (Way* way = Way::get()) { const CardDecodes d = cardDecodes(way->display); c.av1Hardware = d.av1; c.vp9Hardware = d.vp9; c.vp9TenBitHardware = d.vp9Ten; }
  c.tenBit = true;
#endif
  return c;
}

static bool starts(const char* s, const char* p) { return s && strncmp(s, p, strlen(p)) == 0; }

static bool isHdr(const bt_format* f) { return f->quality && strstr(f->quality, "HDR"); }   // as YouTube labels them: "1080p60 HDR"

// Codec preference for a video format; 0 when this machine should not play it.
static int videoPref(const bt_format* f, const DecodeCaps& caps, bool& hardware, bool& hdr) {
  hardware = hdr = false;
  if (f->content_length <= 0 || strchr(f->codecs, ',')) return 0;
  const bool ten = caps.hdr || caps.tenBit;
  if (starts(f->codecs, "av01")) {   // av01.<profile>.<level><tier>.<bit depth>: profile 0, 8-bit
    const char* d = strrchr(f->codecs, '.');
    if (ten && (caps.av1Hardware || caps.av1Software) && starts(f->codecs, "av01.0.") && isHdr(f)) { hdr = true; hardware = caps.av1Hardware; return hardware ? 8 : 1; }
    if (!starts(f->codecs, "av01.0.") || !d || atoi(d + 1) != 8) return 0;
    if (caps.av1Hardware) { hardware = true; return 6; }
    return caps.av1Software ? 3 : 0;
  }
  if (ten && (!strcmp(f->codecs, "vp9.2") || starts(f->codecs, "vp09.02.")) && isHdr(f)) { hdr = true; hardware = caps.vp9TenBitHardware; return hardware ? 7 : 1; }   // profile 2 (10-bit)
  if (!strcmp(f->codecs, "vp9") || starts(f->codecs, "vp09.00.")) {   // profile 0 (8-bit)
    if (caps.vp9Hardware) { hardware = true; return 5; }
    return 2;
  }
  if (starts(f->codecs, "avc1")) { hardware = true; return 4; }   // H.264: every graphics card decodes it
  return 0;
}

int buildLadder(const bt_video* v, const DecodeCaps& caps, Rung* out, int max) {
  const char* ls = bt_video_field(v, "length_seconds");
  const double secs = ls ? atof(ls) : 0;
  int n = 0; int prefs[64];
  for (int i = 0; i < bt_video_format_count(v); i++) {
    const bt_format* f = bt_video_format(v, i);
    if (!starts(f->mime, "video/")) continue;
    bool hw, hdr; const int pref = videoPref(f, caps, hw, hdr);
    if (!pref) continue;
    const Rung r{i, f->width, f->height, f->fps, f->content_length > 0 && secs > 0 ? f->content_length * 8.0 / secs : double(f->bitrate), hw, f->quality, hdr};
    int k = 0;
    while (k < n && out[k].height != f->height) k++;
    if (k < n) {
      if (hdr != out[k].hdr ? hdr == caps.hdr : f->fps > out[k].fps || (f->fps == out[k].fps && pref > prefs[k])) { out[k] = r; prefs[k] = pref; }
      continue;
    }
    if (n == max || n == 64) continue;
    prefs[n] = pref; out[n++] = r;
  }
  for (int a = 1; a < n; a++)
    for (int b = a; b > 0 && out[b].height < out[b - 1].height; b--) { Rung t = out[b]; out[b] = out[b - 1]; out[b - 1] = t; int p = prefs[b]; prefs[b] = prefs[b - 1]; prefs[b - 1] = p; }
  return n;
}

int autoTop(const Rung* r, int n, int screenRows) {
  int top = 0;
  for (int i = 0; i < n; i++) if (r[i].height <= screenRows * 1.02 && (r[i].width < r[i].height ? r[i].width : r[i].height) < 4320) top = i;   // (2%: a Short's 1920 rows on a screen of 1912)
  return top;
}

bool beyond4K(const Rung& r) { return (r.width > 0 && r.width < r.height ? r.width : r.height) > 2160; }

int chooseAudio(const bt_video* v, const char* audioLanguage) {
  int audioIndex = -1;
  long long bestAudio = -1;
  const int n = bt_video_format_count(v);
  // Videos dubbed by YouTube carry several audio tracks: the one asked for, else the original, else YouTube's default.
  int bestTrack = 4;
  bool byLanguage = false;
  for (int i = 0; i < n && audioLanguage && *audioLanguage; i++) { const bt_format* f = bt_video_format(v, i); if (starts(f->mime, "audio/") && f->content_length > 0 && !strcmp(f->audio_language, audioLanguage)) byLanguage = true; }
  for (int i = 0; i < n && !byLanguage; i++) { const bt_format* f = bt_video_format(v, i); if (starts(f->mime, "audio/") && f->content_length > 0) { const int t = f->audio_track == 0 ? 1 : f->audio_track; if (t < bestTrack) bestTrack = t; } }
  for (int i = 0; i < n; i++) {
    const bt_format* f = bt_video_format(v, i);
    if (f->content_length <= 0 || !starts(f->mime, "audio/")) continue;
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
  return audioIndex;
}
