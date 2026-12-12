// Adaptive quality: picks a rung of the video's ladder (formats.h) from what the network and this machine manage,
// measured the whole time a video plays. Called once a second by the player; plain logic, no Qt or mpv here.
//
// Network: the speed media downloads actually get (bytes over the time spent downloading them, so idle time while the
// buffer is full does not count), smoothed two ways (fast and slow) and taken as the lower of the two; and the seconds
// of video buffered ahead. Machine: frames the player drops or shows late.
//
// Down: playback stalled for data, or the buffer under 10 s and shrinking while downloads are slower than the
// stream; then to what the speed carries. More than 5% of frames dropped over 10 s: one step down, and that quality
// is barred for 1 minute, then 2, 4 ... while it keeps failing (10 frames at least; not around stalls or resizes). Up: after 30 calm seconds, buffer 15 s or more, no
// dropped frames, downloads 1.5 times the next quality's bitrate. Never above what the player's size shows (cap).
#pragma once
#include <string>
#include <vector>
#include "formats.h"

class Abr {
 public:
  struct Sample {
    double nowMs = 0;
    bool playing = false;      // not paused, not loading
    bool stalled = false;      // waiting for data (mpv's paused-for-cache)
    double bufferSec = 0;      // video buffered ahead of the playing position
    long long netBytes = 0, netMs = 0;   // downloaded so far (video streams, all of them, summed): only the growth counts
    long long dropped = 0;     // frames dropped or late so far (this file)
    double frames = 0;         // frames due so far (this file): seconds played * frame rate
  };
  // A new file is loading (another video, or another quality of this one): its first seconds are not judged.
  void loaded(double nowMs);
  void seeked(double nowMs) { m_graceUntil = nowMs + 6000; m_bufN = 0; }
  // The player changed size (fullscreen): frames drop while the picture is set up again; not counted for 3 s.
  void resized(double nowMs) { m_stallAt = nowMs; }
  // The rung to start a video with: what the speed measured so far carries, else the best one decoded in hardware.
  int initial(const Rung* r, int n, int cap, double nowMs) const;
  // Once a second. cur: the rung playing; cap: the highest the player's size needs. Returns the rung to switch to,
  // or -1 to stay; why says what decided it.
  int tick(const Sample& s, const Rung* r, int n, int cur, int cap, std::string& why);
  double estimate() const { return m_have >= 400e3 ? (m_fast < m_slow ? m_fast : m_slow) : 0; }   // bits per second, 0 unknown
  double bufferTrend() const;   // seconds of buffer gained (+) or lost (-) over the last 6 s

 private:
  void addSpeed(double bps, double ms);
  double m_fast = 0, m_slow = 0, m_have = 0;   // speed estimates (bits/s); bytes measured so far
  long long m_lastBytes = -1, m_lastMs = 0;
  long long m_lastDropped = 0; double m_lastFrames = 0;
  double m_dropWin[10] = {0}, m_frameWin[10] = {0}; int m_winPos = 0;   // the last 10 s
  double m_bufHist[8] = {0}; int m_bufN = 0;   // buffer, the last 8 s
  double m_graceUntil = 0, m_switchAt = -1e12, m_overCapSince = 0, m_stallAt = -1e12;
  // Heights that dropped frames: none of them, nor anything taller, until their time is up. Each height's time doubles
  // when it fails again within 3 minutes of being allowed back (1, 2, 4, 8 minutes at most).
  struct Bar { int height; double until, len; };
  std::vector<Bar> m_bars;
  void bar(int height, double nowMs, double& len);
 public:
  int barredHeight(double nowMs) const {   // the lowest height barred now, 0 if none
    int h = 0;
    for (const Bar& b : m_bars) if (nowMs < b.until && (!h || b.height < h)) h = b.height;
    return h;
  }
};
