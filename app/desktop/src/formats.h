// Which formats to play: the best video this machine decodes well, plus one audio stream.
#pragma once
#include "boxtube.h"

struct DecodeCaps {
  bool av1Hardware = false;   // AV1 is offered only with a hardware decoder (no software AV1)
  bool vp9Hardware = false;
  int maxHeight = 1080;       // screen height in pixels, at least 720
};

DecodeCaps probeDecodeCaps(int screenPixelHeight);
// Indices into the video's format list; -1 if none fits.
void chooseFormats(const bt_video* v, const DecodeCaps& caps, int& videoIndex, int& audioIndex);
