// Which formats to play: a ladder of video qualities this machine plays (one per picture height, the codec chosen per
// height), plus one audio stream.
#pragma once
#include "boxtube.h"

struct DecodeCaps {
  bool av1Hardware = false;
  bool vp9Hardware = false;
  bool av1Software = true;    // dav1d is always there (in libmpv; on macOS its own)
  bool tenBit = false;        // the player shows 10-bit pictures: HDR formats can be played, if need be in software
  bool vp9TenBitHardware = false;
  bool hdr = false;           // HDR formats go before the others (PlayerItem::hdr)
  int maxHeight = 1080;       // screen height in pixels, at least 720: live broadcasts come no taller, nor does Auto go higher (autoTop)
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
// then AV1 in software, then VP9 in software. With caps.hdr an HDR format goes before all others of its height; else
// (caps.tenBit) it is taken only for a height that comes in no other way, as 8K often does. Taller than the screen, or
// too much for this machine, is offered as well: for whoever chooses it.
int buildLadder(const bt_video* v, const DecodeCaps& caps, Rung* out, int max);
// The highest quality Auto may pick on a screen of so many rows: none taller than it, and never 8K. At least 0 (n > 0).
int autoTop(const Rung* r, int n, int screenRows);
// Above 4K: chosen for one video, not kept for those after it.
bool beyond4K(const Rung& r);
// The audio stream: Opus, else AAC-LC, stereo, highest bitrate; of the track in that language ("" for the original,
// else YouTube's default). -1 if none.
int chooseAudio(const bt_video* v, const char* audioLanguage = "");
