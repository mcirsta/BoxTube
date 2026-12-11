// Which formats to play: the best video this machine decodes well, plus one audio stream.
#pragma once
#include "boxtube.h"

struct DecodeCaps {
  bool av1Hardware = false;   // AV1 is offered only with a hardware decoder (no software AV1)
  bool vp9Hardware = false;
  int maxHeight = 1080;       // screen height in pixels, at least 720
};

DecodeCaps probeDecodeCaps(int screenPixelHeight);
// Indices into the video's format list; -1 if none fits. height: the highest picture to take (0: as the screen
// allows). audioLanguage: that audio track's language ("" for the original, else YouTube's default).
void chooseFormats(const bt_video* v, const DecodeCaps& caps, int& videoIndex, int& audioIndex, int height = 0, const char* audioLanguage = "");
// The picture heights this machine can play for the video, highest first, as "1080p60" labels with their heights.
struct QualityChoice { int height; const char* label; };
int listQualities(const bt_video* v, const DecodeCaps& caps, QualityChoice* out, int max);
