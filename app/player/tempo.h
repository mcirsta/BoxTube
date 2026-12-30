// Sound at another speed with its pitch kept: short pieces are laid over each other where they are most alike (WSOLA).
// From mpv 0.42's audio/filter/af_scaletempo2_internals.c, which was ported from Chromium's audio_renderer_algorithm.cc;
// changed: in C++, interleaved, the time of what comes out is kept here, and at speed 1 what is left comes out as it is.
//
// Copyright 2015 The Chromium Authors. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
//    * Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
//    * Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
//    * Neither the name of Google Inc. nor the names of its
// contributors may be used to endorse or promote products derived from
// this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
#pragma once
#include <vector>

class Tempo {
 public:
  void begin(int channels, int rate, double at);   // what comes in first is of that time
  int needed(double speed) const;                  // samples (of each channel) to add before there is more to take
  void add(const float* samples, int n);
  int take(float* to, int n, double speed);        // how many it was. Speed 1: what was added comes out to its end
  double at(double speed) const { return base + (outputTime - complete * speed) / rate; }   // the time of what is taken next
  double end() const { return base + double(frames) / rate; }                              // and of what is to be added next
 private:
  void drop(int n);
  void peek(int from, int n, std::vector<float>* to) const;
  bool iterate(double speed);
  int best() const;
  int searchAt(double time) const { return int(time - centre + 0.5 + 65536) - 65536; }   // (rounded down below 0 too)
  int channels = 0, rate = 1, window = 0, hop = 0, candidates = 0, searchSize = 0, centre = 0;
  int frames = 0, target = 0, search = 0, complete = 0; bool started = false; double outputTime = 0, base = 0;
  // For each channel: what came in; what goes out (`complete` samples done, then half a window still to be laid over).
  std::vector<std::vector<float>> in, out, optimal, block, wanted;
  std::vector<float> overlap, transition;
};
