// What PlayerItem plays, and what its open streams have downloaded (playeritem*.cpp).
#pragma once
#include <memory>
#include <mutex>
#include <vector>
#include "boxtube.h"
#include "formats.h"

struct Playing {
  std::shared_ptr<bt_video> own;   // shared by the Playing of another quality or audio track of the same video
  bt_video* video = nullptr;
  int videoIndex = -1, audioIndex = -1, seq = 0;
  bool live = false;   // bt://<seq>/live: the core joins the broadcast's HLS segments (bt_live_open)
  bool audioOnly = false;   // the audio stream alone (videoIndex -1, rung -1)
  bool sabr = false;   // both streams over one SABR session (bt_sabr_stream_open): formats without addresses, or the setting
  std::vector<Rung> ladder;   // the video's qualities, lowest first (formats.h)
  int rung = -1;              // the one playing (videoIndex is its format)
};

// What the open video streams have downloaded, for Abr's speed estimate: bytes and the time spent downloading them,
// counted on as streams open and close.
struct NetStats {
  struct Open { bt_stream* s; long long bytes, ms; };
  std::mutex m;
  std::vector<Open> open;
  long long bytes = 0, ms = 0;
  void collect(Open& o) {
    long long b = 0, t = 0;
    if (bt_stream_stats(o.s, &b, &t)) return;
    bytes += b - o.bytes; ms += t - o.ms; o.bytes = b; o.ms = t;
  }
  void add(bt_stream* s) { std::lock_guard<std::mutex> lk(m); open.push_back({s, 0, 0}); }
  void remove(bt_stream* s) {
    std::lock_guard<std::mutex> lk(m);
    for (size_t i = 0; i < open.size(); i++) if (open[i].s == s) { collect(open[i]); open.erase(open.begin() + i); break; }
  }
  void totals(long long& b, long long& t) { std::lock_guard<std::mutex> lk(m); for (auto& o : open) collect(o); b = bytes; t = ms; }
};
