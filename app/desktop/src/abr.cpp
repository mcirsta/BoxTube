#include "abr.h"
#include <cmath>
#include <cstdio>

static std::string mbps(double bps) {
  char b[32];
  snprintf(b, sizeof b, bps >= 1e6 ? "%.1f Mbps" : "%.0f kbps", bps >= 1e6 ? bps / 1e6 : bps / 1e3);
  return b;
}

void Abr::loaded(double nowMs) {
  m_graceUntil = nowMs + 8000;   // opening and the first fill of the buffer
  m_switchAt = nowMs;
  m_lastDropped = -1; m_lastFrames = -1;   // counted from the next sample on
  for (int i = 0; i < 10; i++) m_dropWin[i] = m_frameWin[i] = 0;
  m_bufN = 0;
  m_overCapSince = 0;
}

void Abr::bar(int height, double nowMs, double& len) {
  for (Bar& b : m_bars) if (b.height == height) {
    b.len = nowMs - b.until < 180000 ? (b.len * 2 > 480000 ? 480000 : b.len * 2) : 60000;
    b.until = nowMs + b.len; len = b.len;
    return;
  }
  m_bars.push_back({height, nowMs + 60000, 60000});
  len = 60000;
}

void Abr::addSpeed(double bps, double ms) {
  // Weighted by download time: a half-life of 3 s (fast) and 10 s (slow) of downloading.
  const double af = 1 - std::pow(0.5, ms / 3000), as = 1 - std::pow(0.5, ms / 10000);
  if (m_have <= 0) m_fast = m_slow = bps;
  m_fast += af * (bps - m_fast);
  m_slow += as * (bps - m_slow);
  m_have += bps * ms / 8000;
}

double Abr::bufferTrend() const {
  if (m_bufN < 6) return 0;
  const int last = (m_bufN - 1) % 8, before = (m_bufN - 6) % 8;
  return m_bufHist[last] - m_bufHist[before];
}

int Abr::initial(const Rung* r, int n, int cap, double nowMs) const {
  if (n <= 0) return -1;
  if (cap < 0 || cap >= n) cap = n - 1;
  const int barred = barredHeight(nowMs);
  if (const double est = estimate()) {   // the speed seen so far, with a margin
    int pick = 0;
    for (int i = 0; i <= cap; i++) if (r[i].bps * 1.25 <= est && (!barred || r[i].height < barred)) pick = i;
    return pick;
  }
  for (int i = cap; i >= 0; i--) if (r[i].hardware && (!barred || r[i].height < barred)) return i;
  for (int i = cap; i >= 0; i--) if (r[i].height <= 1080 && (!barred || r[i].height < barred)) return i;
  return 0;
}

int Abr::tick(const Sample& s, const Rung* r, int n, int cur, int cap, std::string& why) {
  why.clear();
  // Download speed: what has grown since the last measurement, once there is enough of it to time.
  if (m_lastBytes < 0 || s.netBytes < m_lastBytes) { m_lastBytes = s.netBytes; m_lastMs = s.netMs; }
  const long long db = s.netBytes - m_lastBytes, dm = s.netMs - m_lastMs;
  if (db >= 128 * 1024 && dm >= 100) { addSpeed(db * 8000.0 / dm, double(dm)); m_lastBytes = s.netBytes; m_lastMs = s.netMs; }

  // Dropped frames and buffer, the last seconds of playing.
  if (m_lastDropped < 0) { m_lastDropped = s.dropped; m_lastFrames = s.frames; }
  const double dd = s.dropped >= m_lastDropped ? double(s.dropped - m_lastDropped) : 0;
  const double df = s.frames >= m_lastFrames ? s.frames - m_lastFrames : 0;
  m_lastDropped = s.dropped; m_lastFrames = s.frames;
  if (!s.playing) return -1;
  if (s.nowMs < m_graceUntil) return -1;   // starting (a few frames drop as playback begins) or just seeked: not counted
  // Around a stall frames drop as playback catches up, and after a resize while the picture is set up again: that
  // says nothing about the machine.
  if (s.stalled) m_stallAt = s.nowMs;
  const bool nearStall = s.nowMs - m_stallAt < 3000;
  m_dropWin[m_winPos] = nearStall ? 0 : dd; m_frameWin[m_winPos] = nearStall ? 0 : df; m_winPos = (m_winPos + 1) % 10;
  m_bufHist[m_bufN % 8] = s.bufferSec; m_bufN++;
  if (n <= 0 || cur < 0 || cur >= n) return -1;
  if (cap < 0 || cap >= n) cap = n - 1;

  double drops = 0, frames = 0;
  for (int i = 0; i < 10; i++) { drops += m_dropWin[i]; frames += m_frameWin[i]; }
  const double est = estimate();
  const double curBps = r[cur].bps;
  char b[160];

  // The machine: frames dropped or late.
  if (frames >= 120 && drops >= 10 && drops > 0.05 * frames && cur > 0) {
    double len = 0;
    bar(r[cur].height, s.nowMs, len);
    snprintf(b, sizeof b, "%.0f%% of frames dropped; %dp barred for %.0f s", 100 * drops / frames, r[cur].height, len / 1000);
    why = b;
    m_switchAt = s.nowMs;
    return cur - 1;
  }

  // The player got smaller (left fullscreen): down to what it shows, once that has lasted 5 s.
  if (cur > cap) {
    if (!m_overCapSince) m_overCapSince = s.nowMs;
    if (s.nowMs - m_overCapSince >= 5000) { why = "player smaller"; m_switchAt = s.nowMs; return cap; }
  } else m_overCapSince = 0;

  // The network: stalled, or the buffer running out.
  auto fits = [&](double budget) { int k = 0; for (int i = 0; i <= cap; i++) if (r[i].bps <= budget) k = i; return k; };
  if (cur > 0 && s.stalled && !(est > 0 && fits(0.7 * est) >= cur)) {   // a stall while the speed carries this quality: a refill
    int t = est > 0 ? fits(0.7 * est) : cur - 1;
    snprintf(b, sizeof b, "stalled for data; network %s, stream %s", est > 0 ? mbps(est).c_str() : "unknown", mbps(curBps).c_str());
    why = b; m_switchAt = s.nowMs;
    return t;
  }
  const double trend = bufferTrend();
  if (cur > 0 && m_bufN >= 6 && s.bufferSec < 10 && trend < -1 && (est <= 0 || est < 1.2 * curBps)) {
    int t = est > 0 ? fits(0.8 * est) : cur - 1;
    if (t >= cur) t = cur - 1;
    snprintf(b, sizeof b, "buffer %.0f s and falling; network %s, stream %s", s.bufferSec, est > 0 ? mbps(est).c_str() : "unknown", mbps(curBps).c_str());
    why = b; m_switchAt = s.nowMs;
    return t;
  }

  // Up: calm for 30 s, a good buffer, no dropped frames, and downloads well ahead of the next quality.
  if (s.nowMs - m_switchAt >= 30000 && s.bufferSec >= 15 && drops <= 0.005 * frames && est > 0 && cur < cap) {
    const int barred = barredHeight(s.nowMs);
    int t = -1;
    for (int i = cur + 1; i <= cap; i++) if (r[i].bps * 1.5 <= est && (!barred || r[i].height < barred)) t = i;
    // A height that dropped frames before (its bar is up): back one step at a time, the lower failures first.
    if (t > cur + 1) for (const Bar& b : m_bars) if (b.height <= r[t].height) { t = cur + 1; break; }
    if (t > cur) {
      snprintf(b, sizeof b, "network %s, buffer %.0f s", mbps(est).c_str(), s.bufferSec);
      why = b; m_switchAt = s.nowMs;
      return t;
    }
  }
  return -1;
}
