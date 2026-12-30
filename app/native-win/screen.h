// How bright a screen can go, as Windows has it set now.
#pragma once

struct ScreenLight {
  bool hdr = false;                  // "Use HDR" is on: it takes brightness as such (PQ)
  double peak = 0, white = 0;        // cd/m2, with hdr: the most it shows, and what white in ordinary windows is
};
// monitor: an HMONITOR. Any thread; cheap, asked anew only when Windows says that something about the screens has changed.
// Test hook, as in the app: BOXTUBE_TEST_SCREEN=2160x3.0 takes the screen as an HDR one that goes three times as bright as white.
ScreenLight screenLight(void* monitor);
