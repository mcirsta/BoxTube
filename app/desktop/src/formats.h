// Which formats to play: a ladder of video qualities this machine plays (one per picture height, the codec chosen per
// height), plus one audio stream.
#pragma once
#include "boxtube.h"

struct DecodeCaps {
  bool av1Hardware = false;
  bool vp9Hardware = false;
  bool av1Software = true;    // dav1d is always there (in libmpv; on macOS its own)
  bool hdr = false;           // HDR formats too (PlayerItem::setHdr); only where the hardware decodes 10-bit VP9
  int maxHeight = 1080;       // screen height in pixels, at least 720: nothing taller is offered
};

DecodeCaps probeDecodeCaps(int screenPixelHeight);

// One quality of a video. bps: its average bitrate (size / length), else YouTube's figure.
struct Rung {
  int index;          // into the video's format list
  int width, height, fps;
  double bps;
  bool hardware;      // decoded by the graphics card here
  const char* label;  // "1080p60", "1080p60 HDR"
  bool hdr = false;
};
// The video's qualities, lowest first. Per height: the highest frame rate, then hardware decoding (AV1, VP9, H.264),
// then AV1 in software, then VP9 in software. 8-bit only; with caps.hdr an HDR format goes before all others of its height.
int buildLadder(const bt_video* v, const DecodeCaps& caps, Rung* out, int max);
// The audio stream: Opus, else AAC-LC, stereo, highest bitrate; of the track in that language ("" for the original,
// else YouTube's default). -1 if none.
int chooseAudio(const bt_video* v, const char* audioLanguage = "");
