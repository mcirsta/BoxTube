// PlayerItem on macOS's own parts (app/native-mac).
#include "playeritem.h"
#include "playing.h"
#include "macos.h"
#include "nativeplayer.h"
#include "nativesurface.h"
#include <QQuickWindow>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <thread>

namespace {
struct Cue { double start, end; QString text; };
std::vector<Cue> parseWebVtt(const QByteArray& vtt) {
  static const QRegularExpression times("^(?:(\\d+):)?(\\d+):(\\d+)[.,](\\d+)\\s+-->\\s+(?:(\\d+):)?(\\d+):(\\d+)[.,](\\d+)"), tags("<[^>]*>");
  std::vector<Cue> out; Cue cue; QStringList text; bool in = false;
  auto done = [&] { if (in && !text.isEmpty()) { cue.text = text.join('\n'); out.push_back(cue); } in = false; text.clear(); };
  for (QString line : QString::fromUtf8(vtt).split('\n')) {
    if (line.endsWith('\r')) line.chop(1);
    const QRegularExpressionMatch m = times.match(line);
    if (m.hasMatch()) {
      done(); in = true;
      auto at = [&m](int i) { return m.captured(i).toDouble() * 3600 + m.captured(i + 1).toDouble() * 60 + m.captured(i + 2).toDouble() + ("0." + m.captured(i + 3)).toDouble(); };
      cue.start = at(1); cue.end = at(5);
    }
    else if (line.isEmpty()) done();   // (a line of one space is a blank line of the cue)
    else if (in) {
      line.remove(tags);
      line.replace("&lt;", "<").replace("&gt;", ">").replace("&nbsp;", QChar(0xa0)).replace("&lrm;", "").replace("&rlm;", "").replace("&quot;", "\"").replace("&#39;", "'").replace("&amp;", "&");
      if (!line.trimmed().isEmpty()) text << line.trimmed();
    }
  }
  done();
  return out;
}

// A stream of the core's. Opening one can wait for the network (a SABR session), so it is done on a thread of its own, which
// a player being closed does not wait for.
struct Opening {
  std::shared_ptr<Playing> p; std::shared_ptr<NetStats> net;   // net: video streams
  std::mutex m; std::condition_variable cv;
  bt_stream* s = nullptr; bool done = false, cancelled = false;
  ~Opening() { if (!s) return; if (net) net->remove(s); bt_stream_close(s); }
  void openLive(int maxHeight) { opened(bt_live_open(PlayerItem::core(), p->video, maxHeight)); }
  void open(bool video, long long ahead) {
    { std::lock_guard<std::mutex> g(m); if (cancelled) { done = true; return; } }
    const bt_format *v = bt_video_format(p->video, p->videoIndex), *a = bt_video_format(p->video, p->audioIndex);
    opened(p->sabr ? bt_sabr_stream_open(PlayerItem::core(), p->video, v, a, video ? 0 : 1, ahead) : bt_stream_open(PlayerItem::core(), p->video, video ? v : a, ahead));
  }
  void opened(bt_stream* got) {
    if (!got) qWarning("media stream: %s", bt_last_error(PlayerItem::core()));
    else if (net) net->add(got);
    { std::lock_guard<std::mutex> g(m); s = got; done = true; if (s && cancelled) bt_stream_cancel(s); }
    cv.notify_all();
  }
};
struct CoreSource : ByteSource {
  std::shared_ptr<Opening> o;
  explicit CoreSource(std::shared_ptr<Opening> x) : o(std::move(x)) {}
  ~CoreSource() override { cancel(); }
  bt_stream* stream() { std::unique_lock<std::mutex> g(o->m); o->cv.wait(g, [this] { return o->done || o->cancelled; }); return o->cancelled ? nullptr : o->s; }
  int64_t read(void* b, int64_t n) override {
    bt_stream* s = stream();
    const long long r = s ? bt_stream_read(s, b, n) : -1;
    if (r < 0 && s) qWarning("media read failed: %s", bt_last_error(PlayerItem::core()));
    return r;
  }
  int64_t seek(int64_t at) override { bt_stream* s = stream(); return s ? bt_stream_seek(s, at) : -1; }
  int64_t size() override { bt_stream* s = stream(); return s ? bt_stream_size(s) : -1; }
  void cancel() override { { std::lock_guard<std::mutex> g(o->m); if (o->cancelled) return; o->cancelled = true; if (o->s) bt_stream_cancel(o->s); } o->cv.notify_all(); }
};
}  // namespace

struct PlayerItem::Backend {
  PlayerItem* item;
  NativePlayer player;
  NativeSurface surface;   // after player, whose layer outlives it
  QTimer timer;
  std::vector<Cue> cues;   // the subtitles, which the page draws
  int64_t dropped = -1; bool seen = false;
  explicit Backend(PlayerItem* i) : item(i), surface(i, player.layer()) {}
  void tick();             // the position, ten times a second and after seeking
  void showCue();
};

PlayerItem::PlayerItem(QQuickItem* parent) : QQuickItem(parent), m_b(std::make_unique<Backend>(this)) {
  init();
  m_b->player.changed = [this] { playerEvents(); };
  connect(&m_b->timer, &QTimer::timeout, this, [this] { m_b->tick(); });
  m_b->timer.setInterval(100);
}

PlayerItem::~PlayerItem() { m_b->player.changed = nullptr; }

QSGNode* PlayerItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) { return NativeSurface::hole(old, boundingRect()); }

void PlayerItem::releaseResources() {}

bool PlayerItem::hdrPossible() const { return m_caps.vp9TenBitHardware || m_caps.av1Hardware; }
double PlayerItem::screenHeadroom() const { return macHeadroom(window()); }

void PlayerItem::openStreams(std::shared_ptr<Playing> p, double start, bool same) {
  NativePlayer& player = m_b->player;
  const bool paused = same ? m_paused : m_openPaused;
  m_openPaused = false; m_eof = false; m_cacheStalled = false; m_cacheSec = 0; m_dropVo = m_dropDec = 0; m_b->dropped = -1;
  if (!same) { m_duration = 0; emit durationChanged(); }
  if (p->live) {
    const auto both = std::make_shared<Opening>(); both->p = p;
    const int height = m_caps.maxHeight;
    std::thread([both, height] { both->openLive(height); }).detach();
    player.openLive(std::make_unique<CoreSource>(both), paused);
  } else {
    std::shared_ptr<Opening> v, a;
    if (!p->audioOnly) { v = std::make_shared<Opening>(); v->p = p; v->net = m_net; }
    if (p->audioIndex >= 0) { a = std::make_shared<Opening>(); a->p = p; }
    // One after the other: over SABR the second joins the session of the first.
    std::thread([v, a] { if (v) v->open(true, 4 << 20); if (a) a->open(false, 4 << 20); }).detach();
    player.open(v ? std::make_unique<CoreSource>(v) : nullptr, a ? std::make_unique<CoreSource>(a) : nullptr, std::max(0.0, start), paused, same && v);
  }
  player.setRate(m_live ? 1 : m_speed); player.setLoop(m_loop); applyMute();
  m_b->timer.start();
  setStatus(tr("Loading"));
  playerEvents();
}

void PlayerItem::stopStreams() {
  m_b->timer.stop();
  m_b->player.close();
  m_position = 0; m_duration = 0; m_b->cues.clear(); m_b->showCue();
  emit positionChanged(); emit durationChanged();
}

void PlayerItem::Backend::tick() {
  PlayerItem& i = *item;
  if (!player.isOpen()) return;
  // (0 while a file opens: another quality of the same video keeps the length it had.)
  if (const double d = player.duration(); d > 0 && d != i.m_duration) { i.m_duration = d; emit i.durationChanged(); emit i.positionChanged(); }
  const double prev = i.m_position, now = std::max(0.0, player.position());
  if (now == prev) return;
  i.m_position = now; emit i.positionChanged();
  if (!cues.empty()) showCue();
  if (!i.m_fileLoaded) return;
  i.reportProgress();
  if (!i.m_stretches.empty()) i.sponsorTick(prev, now);
}

void PlayerItem::playerEvents() {
  NativePlayer& player = m_b->player;
  m_b->tick();
  if (const std::string e = player.error(); !e.empty()) { setStatus(tr("Playback failed: %1").arg(QString::fromStdString(e))); return; }
  if (player.started() && !m_fileLoaded) { m_fileLoaded = true; setStatus(QString()); addSubtitle(); measure(); }
  if (player.paused() != m_paused) { m_paused = !m_paused; emit pausedChanged(); if (m_paused) reportStretch(true, false); }
  const bool end = player.ended();
  if (end && !m_eof && m_current) { m_eof = true; reportStretch(false, true); emit ended(); return; }
  m_eof = end;
}

void PlayerItem::measure() {
  if (!m_b->player.isOpen()) return;
  const NativePlayer::Stats s = m_b->player.stats();
  m_cacheStalled = m_fileLoaded && s.dry; m_cacheSec = s.buffered;
  // Pictures dropped, as the system counts them: not those of a window nobody can see, which it does not show.
  const bool seen = m_b->surface.seen();
  if (m_b->dropped >= 0 && seen && m_b->seen && s.displayDropped > m_b->dropped) m_dropVo += s.displayDropped - m_b->dropped;
  m_b->dropped = s.displayDropped; m_b->seen = seen; m_dropDec = s.late;
  static const bool log = qEnvironmentVariableIsSet("BOXTUBE_ABR_LOG");   // (also a broadcast, which has no abr: lines)
  if (log) qInfo("player: pos %.1f, %dx%d, buffered %.1f s, stalls %d, sound gaps %d, dropped %lld, failed %d, shown late by %.0f ms in all", m_position, s.width, s.height, s.buffered, s.stalls, s.soundGaps, (long long)m_dropVo, s.failed, s.displayDelay * 1000);
  const QString d = !m_fileLoaded || !*s.codec ? QString() : s.hardware ? QStringLiteral("hardware decoding") : QStringLiteral("software decoding");
  if (d != m_decoder) { m_decoder = d; qInfo("decoder: %s%s, %s", s.codec, s.hdr ? " HDR" : "", qPrintable(d)); updateStreamInfo(); }
}

void PlayerItem::addSubtitle() {
  if (m_subText.isEmpty()) return;
  m_b->cues = parseWebVtt(m_subText);
  m_b->showCue();
}
void PlayerItem::removeSubtitle() { m_b->cues.clear(); m_b->showCue(); }

void PlayerItem::Backend::showCue() {
  QStringList now;
  for (const Cue& c : cues) if (item->m_position >= c.start && item->m_position < c.end) now << c.text;
  const QString t = now.join('\n');
  if (t != item->m_subtitleText) { item->m_subtitleText = t; emit item->subtitleTextChanged(); }
}

void PlayerItem::setSubtitleLift(double f) {
  if (f == m_subLift) return;
  m_subLift = f;
  emit speedChanged();
}

void PlayerItem::setSpeed(double s) {
  if (s < 0.25 || s > 2 || s == m_speed) return;
  m_speed = s;
  emit speedChanged();
  m_b->player.setRate(m_live ? 1 : s);
}

void PlayerItem::setLoop(bool on) {
  if (on == m_loop) return;
  m_loop = on;
  emit loopChanged();
  m_b->player.setLoop(on);
}

void PlayerItem::togglePause() { m_b->player.setPaused(!m_b->player.paused()); }
void PlayerItem::frameStep(int direction) { m_b->player.step(direction); }
void PlayerItem::seekTo(double seconds) { m_b->player.seek(seconds); m_b->tick(); }

void PlayerItem::setVolume(double v) {
  m_volume = std::clamp(v, 0.0, 100.0);
  applyMute();
  emit volumeChanged();
}
void PlayerItem::applyMute() { m_b->player.setVolume(std::pow(m_volume / 100, 3), m_muted || m_sponsorMuted); }   // cubed: even steps to the ear
