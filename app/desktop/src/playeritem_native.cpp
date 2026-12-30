// PlayerItem over our own player: on Windows' parts (app/native-win) or Linux's (app/native-linux), which have the same interface.
#include "nativeplayer.h"
#include "nativesurface.h"
#include "screen.h"
#include "mediasource.h"
#include <QQuickWindow>
#include <algorithm>
#include <cmath>
#include <thread>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <QScreen>
#endif

struct PlayerItem::Backend {
  PlayerItem* item;
  NativePlayer player;
  NativeSurface surface;   // after player, which outlives it
  QTimer timer;
  std::vector<Cue> cues;   // the subtitles, which the page draws
  explicit Backend(PlayerItem* i) : item(i), surface(i, &player) {}
  void tick();             // the position, ten times a second and after seeking
  void showCue();
};

PlayerItem::PlayerItem(QQuickItem* parent) : QQuickItem(parent), m_b(std::make_unique<Backend>(this)) {
  init();
  playerLog = [](const char* line) { qInfo("%s", line); };
  // From the player's threads. (update: it may have another swap chain, which the surface takes up as Qt draws.)
  m_b->player.changed = [this] { QMetaObject::invokeMethod(this, [this] { playerEvents(); update(); }, Qt::QueuedConnection); };
  connect(&m_b->timer, &QTimer::timeout, this, [this] { m_b->tick(); });
  m_b->timer.setInterval(100);
}

PlayerItem::~PlayerItem() {}

QSGNode* PlayerItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) { return NativeSurface::hole(old, boundingRect()); }

void PlayerItem::releaseResources() {}

bool PlayerItem::hdrPossible() const { return m_caps.vp9TenBitHardware || m_caps.av1Hardware || qEnvironmentVariableIsSet("BOXTUBE_TEST_SCREEN"); }
double PlayerItem::screenHeadroom() const {
  if (!window()) return 1;
#ifdef Q_OS_WIN
  const ScreenLight l = screenLight(MonitorFromWindow(reinterpret_cast<HWND>(window()->winId()), MONITOR_DEFAULTTONEAREST));
#else
  const auto* screen = window()->screen() ? window()->screen()->nativeInterface<QNativeInterface::QWaylandScreen>() : nullptr;
  if (!screen) return 1;
  const ScreenLight l = screenLight(screen->output());
#endif
  return l.hdr ? std::max(1.0, l.peak / l.white) : 1;
}

void PlayerItem::openStreams(std::shared_ptr<Playing> p, double start, bool same) {
  NativePlayer& player = m_b->player;
  const bool paused = same ? m_paused : m_openPaused;
  m_openPaused = false; m_eof = false; m_cacheStalled = false; m_cacheSec = 0; m_dropVo = m_dropDec = 0;
  if (!same) { m_duration = 0; emit durationChanged(); }
  player.setSpeed(m_live ? 1 : m_speed); player.setLoop(m_loop); applyMute();
  setStatus(tr("Loading"));
  if (p->live) {
    const auto both = std::make_shared<Opening>(); both->p = p;
    std::thread([both, height = std::min(m_caps.maxHeight, screenRows())] { both->openLive(height); }).detach();
    player.openLive(std::make_unique<CoreSource>(both), paused);
    m_b->timer.start(); playerEvents();
    return;
  }
  std::shared_ptr<Opening> v, a;
  if (!p->audioOnly) { v = std::make_shared<Opening>(); v->p = p; v->net = m_net; }
  if (p->audioIndex >= 0) { a = std::make_shared<Opening>(); a->p = p; }
  // One after the other: over SABR the second joins the session of the first.
  std::thread([v, a] { if (v) v->open(true, 4 << 20); if (a) a->open(false, 4 << 20); }).detach();
  player.open(v ? std::make_unique<CoreSource>(v) : nullptr, a ? std::make_unique<CoreSource>(a) : nullptr, std::max(0.0, start), paused, same && v);
  m_b->timer.start();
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
  if (!player.isOpen()) return;   // (told of before it was closed)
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
  m_cacheStalled = m_fileLoaded && s.dry; m_cacheSec = s.buffered; m_dropDec = s.late;
  static const bool log = qEnvironmentVariableIsSet("BOXTUBE_ABR_LOG");
  if (log) qInfo("player: pos %.1f, %dx%d, buffered %.1f s, shown %d, late %d, stalls %d, sound gaps %d, off %.1f ms (worst %.1f, set right %d), failed %d, card %.1f ms", m_position, s.width, s.height, s.buffered, s.shown, s.late, s.stalls, s.soundGaps, s.syncMs, s.syncWorst, s.corrected, s.failed, s.drawMs);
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
  if (!m_live) m_b->player.setSpeed(s);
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
