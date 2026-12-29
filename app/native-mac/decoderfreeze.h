// What went wrong in the player, for whoever looks into it later.
#pragma once
#include <CoreMedia/CoreMedia.h>
#include <string>
#include <vector>

extern void (*nativeLog)(const char* line);   // gets each line: NSLog, unless the app sets it
void nativeSay(const char* format, ...) __attribute__((format(printf, 1, 2)));

// The hardware decoder does not answer. It runs in a process of its own (VTDecoderXPCService), so this looks from outside, in the
// background: which programs have the graphics chip's video part open and how busy they are, the stacks of the decoder processes
// and of this one, and whether macOS restarts the chip in the next 30 s. That goes to the log and to <nativeFreezeFolder>/decoder-<date>…
// (nothing if empty; the last three freezes are kept).
extern std::string nativeFreezeFolder;
// `head` and `config` with the samples since the last key frame: to be given to the decoder again (decodecheck --replay <….frozen>).
void decoderFroze(const std::string& head, CFDataRef config, const std::vector<CMBlockBufferRef>& samples);
