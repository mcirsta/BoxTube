#include "playeritem.h"
#include "playing.h"
#include <QDateTime>
#include "downloads.h"
#include "sponsorblock.h"
#include <QQmlEngine>
#include <QGuiApplication>
#include <QMetaObject>
#include <QPointer>
#include <QRegularExpression>
#include <QQuickWindow>
#include <QRunnable>
#include <QSGSimpleTextureNode>
#include <QScreen>
#include <QSettings>
#include <QLocale>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <QtGlobal>
#include <cstring>
#include <thread>
bt_core* g_btCore = nullptr;   // set by main()
bt_core* PlayerItem::core() { return g_btCore; }
namespace {

// ---- link parsing: watch?v=, youtu.be/, /shorts/, /embed/, /live/ or a bare id; t= / start= as start time
bool parseLink(const QString& text, QString& id, double& start) {
  const QString s = text.trimmed();
  static const QRegularExpression bare("^[A-Za-z0-9_-]{11}$");
  static const QRegularExpression inLink("(?:[?&]v=|youtu\\.be/|/shorts/|/embed/|/live/)([A-Za-z0-9_-]{11})");
  static const QRegularExpression time("[?&#](?:t|start)=(?:(\\d+)h)?(?:(\\d+)m)?(\\d+)s?(?:&|$)");
  start = 0;
  if (bare.match(s).hasMatch()) { id = s; return true; }
  const QRegularExpressionMatch m = inLink.match(s);
  if (!m.hasMatch()) return false;
  id = m.captured(1);
  const QRegularExpressionMatch t = time.match(s);
  if (t.hasMatch()) start = t.captured(1).toDouble() * 3600 + t.captured(2).toDouble() * 60 + t.captured(3).toDouble();
  return true;
}

int hdrSetting() { const QVariant v = QSettings().value("player/hdr"); return v.isValid() ? int(v.toBool()) : -1; }

// Test hook: BOXTUBE_TEST_SCREEN=1912x1.0 takes the screen as that tall (pixels) and that bright (1: no more than white).
double testScreen(int part, double real) { static const QByteArray s = qgetenv("BOXTUBE_TEST_SCREEN"); return s.isEmpty() ? real : s.split('x').value(part).toDouble(); }

}  // namespace

// The part of the constructor every system shares; the constructor itself is the player's (playeritem_win.cpp, playeritem_mac.cpp, playeritem_mpv.cpp).
void PlayerItem::init() {
  setFlag(ItemHasContents);
  static const DecodeCaps caps = [] {   // once for the app: every tab's player makes its own PlayerItem
    QScreen* sc = QGuiApplication::primaryScreen();
    return probeDecodeCaps(sc ? int(sc->size().height() * sc->devicePixelRatio()) : 1080);
  }();
  m_caps = caps;
  m_wantHdr = hdrSetting();
  qInfo("hardware decoders: AV1 %s, VP9 %s, 10-bit VP9 %s", m_caps.av1Hardware ? "yes" : "no", m_caps.vp9Hardware ? "yes" : "no", m_caps.vp9TenBitHardware ? "yes" : "no");
  m_net = std::make_shared<NetStats>();
  connect(&m_abrTimer, &QTimer::timeout, this, &PlayerItem::onAbrTick);
  m_abrTimer.start(1000);
}

void PlayerItem::geometryChange(const QRectF& now, const QRectF& before) {
  QQuickItem::geometryChange(now, before);
  if (now.size() != before.size()) m_abr.resized(double(QDateTime::currentMSecsSinceEpoch()));
}

void PlayerItem::open(const QString& linkOrId) {
  QString id; double start = 0;
  if (!parseLink(linkOrId, id, start)) { setStatus(tr("Not a YouTube link or video id")); return; }
  m_openPaused = false;
  load(id, start);
}

void PlayerItem::openAt(const QString& videoId, double seconds, bool paused) {
  m_openPaused = paused;
  load(videoId, std::max(0.0, seconds));
}

void PlayerItem::load(const QString& id, double start) {
  const int ticket = ++m_resolving;
  setBusy(true); setStatus(tr("Loading"));
  setSponsor(QString(), 0);
  QPointer<PlayerItem> self(this);
  const QByteArray idUtf8 = id.toUtf8();
  const QByteArray sponsorWanted = SponsorBlock::wanted().toUtf8();   // "" when SponsorBlock is off
  std::thread([self, ticket, idUtf8, start, sponsorWanted] {
    bt_video* v = nullptr;
    const int rc = bt_resolve(PlayerItem::core(), idUtf8.constData(), nullptr, &v);
    const QString err = rc ? QString::fromUtf8(bt_last_error(PlayerItem::core())) : QString();
    const bool live = v && !strcmp(bt_video_field(v, "live"), "1");
    const double length = v ? atof(bt_video_field(v, "length_seconds")) : 0;
    QMetaObject::invokeMethod(qApp, [self, ticket, v, err, start] {
      if (!self || ticket != self->m_resolving) { bt_video_free(v); return; }   // window gone, or a newer request
      self->setBusy(false);
      if (!v) { self->setStatus(err); return; }
      auto p = std::make_shared<Playing>();
      p->own.reset(v, bt_video_free); p->video = v;
      p->live = !strcmp(bt_video_field(v, "live"), "1") && *bt_video_field(v, "hls");
      self->m_onceHeight = 0;
      self->m_audioLang.clear();   // each video starts in its original language
      // and with its video, unless the setting "playback/audioOnly" (AudioOnlyChoice.qml) says audio only
      const bool audioOnly = QSettings().value("playback/audioOnly", false).toBool();
      if (!p->live) {
        self->m_wantHdr = hdrSetting();
        p->ladder = self->ladder(v);
        p->audioIndex = chooseAudio(v, "");
        p->audioOnly = audioOnly && p->audioIndex >= 0;
        if (!p->audioOnly) {
          p->rung = self->pickRung(*p);
          if (p->rung >= 0) p->videoIndex = p->ladder[p->rung].index;
        }
      }
      self->m_wantAudioOnly = p->audioOnly;   // the Quality menu shows what plays
      if (!p->live && !p->audioOnly && p->videoIndex < 0) { self->setStatus(tr("No playable video format")); return; }
      self->play(p, start);
    }, Qt::QueuedConnection);
    // SponsorBlock, once the video plays: its marked stretches (about 0.15 s; nothing if the server is slow or down)
    if (!v || live || sponsorWanted.isEmpty()) return;
    char* text = nullptr;
    if (bt_sponsor_segments(PlayerItem::core(), idUtf8.constData(), sponsorWanted.constData(), &text)) {
      qInfo("SponsorBlock: %s", bt_last_error(PlayerItem::core()));
      return;
    }
    const QString lines = QString::fromUtf8(text);
    bt_free(text);
    QMetaObject::invokeMethod(qApp, [self, ticket, lines, length] {
      if (self && ticket == self->m_resolving) self->setSponsor(lines, length);
    }, Qt::QueuedConnection);
  }).detach();
}

void PlayerItem::setSponsor(const QString& text, double length) {
  m_stretches.clear(); m_sponsorMarks.clear(); m_sponsorHighlight = -1; m_sponsorLabel.clear(); m_lastSkipped = -1;
  int stale = 0;
  for (const QString& line : text.split('\n', Qt::SkipEmptyParts)) {
    const QStringList f = line.split('\t');
    if (f.size() < 5) continue;
    const double a = f[0].toDouble(), b = f[1].toDouble(), marked = f[4].toDouble();
    const QString& cat = f[2]; const QString& action = f[3];
    const int mode = SponsorBlock::mode(cat);
    if (mode == SponsorBlock::Off) continue;
    // marked on a video of another length (since cut or replaced): its times would be wrong
    if (marked > 0 && length > 0 && std::abs(marked - length) > 2.5) { ++stale; continue; }
    if (action == "full") { if (m_sponsorLabel.isEmpty()) m_sponsorLabel = SponsorBlock::label(cat); continue; }
    if (action == "poi") { if (m_sponsorHighlight < 0) m_sponsorHighlight = a; }
    else if (action != "skip" && action != "mute") continue;
    else if (b <= a) continue;
    else if (mode == SponsorBlock::Skip) m_stretches.push_back({a, b, cat, action == "mute"});
    m_sponsorMarks.append(QVariantMap{{"start", a}, {"end", std::max(a, b)}, {"color", SponsorBlock::color(cat)}});
  }
  if (!text.isEmpty()) qInfo("SponsorBlock: %lld stretches to skip or mute, %lld marks%s%s", (long long)m_stretches.size(), (long long)m_sponsorMarks.size(),
                             m_sponsorHighlight >= 0 ? ", a highlight" : "", stale ? qPrintable(QStringLiteral(", %1 for another length left out").arg(stale)) : "");
  if (m_sponsorMuted) { m_sponsorMuted = false; applyMute(); }
  emit sponsorChanged();
}

// Skips a stretch the playback runs into: the position was just before its start (or the video starts in it), not
// a seek that landed inside it (that one plays: the person chose it). Mutes while in a mute stretch.
void PlayerItem::sponsorTick(double prev, double pos) {
  bool mute = false;
  for (size_t i = 0; i < m_stretches.size(); i++) {
    Stretch& s = m_stretches[i];
    const bool inside = pos >= s.start && pos < s.end - 0.2;
    if (!inside) { s.skipping = false; continue; }
    if (s.mute) { mute = mute || !s.kept; continue; }
    if (s.skipping || s.kept) continue;
    if (!((prev >= s.start - 1.5 && prev <= s.start + 1) || (s.start < 1 && pos < 3))) continue;
    s.skipping = true; m_lastSkipped = int(i);
    qInfo("SponsorBlock: skipping %s, %.1f to %.1f s", qPrintable(s.category), s.start, s.end);
    seekTo(s.end);
    emit sponsorSkipped(SponsorBlock::label(s.category));
  }
  if (mute != m_sponsorMuted) { qInfo("SponsorBlock: %s at %.1f s", mute ? "muting" : "sound back", pos); m_sponsorMuted = mute; applyMute(); }
}

void PlayerItem::undoSponsorSkip() {
  if (m_lastSkipped < 0 || m_lastSkipped >= int(m_stretches.size())) return;
  Stretch& s = m_stretches[m_lastSkipped];
  s.kept = true;
  seek(s.start);
}

void PlayerItem::play(std::shared_ptr<Playing> p, double start, bool same) {
  if (!same) {
    reportStretch(false, true);
    m_report = Report();
    m_subText.clear(); m_subIndex = -1; ++m_subTicket;
  }
  m_report.p = p;
  m_fileLoaded = false;
  m_abr.loaded(QDateTime::currentMSecsSinceEpoch());
  m_framesDue = 0; m_lastPos = -1;
  if (!p->live && p->rung >= 0) {
    const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const int cap = capRung(*p);
    if (!same) logOffer(*p);
    qInfo("quality: playing %s %s (%s), %s; player %.0fx%.0f px, fills at %s; network %.1f Mbps", p->ladder[p->rung].label,
          bt_video_format(p->video, p->videoIndex)->codecs, p->ladder[p->rung].hardware ? "hardware" : "software", chosenHeight() ? "chosen" : "Auto",
          width() * dpr, height() * dpr, cap >= 0 ? p->ladder[cap].label : "-", m_abr.estimate() / 1e6);
  }
  if (!p->live) {   // the setting "playback/sabr" (StreamingChoices.qml) forces SABR, for testing it
    const bt_format* f = bt_video_format(p->video, p->videoIndex);
    const bt_format* a = p->audioIndex >= 0 ? bt_video_format(p->video, p->audioIndex) : nullptr;
    p->sabr = bt_use_sabr(p->video, f, a, QSettings().value("playback/sabr", false).toBool()) != 0;
    if (p->sabr) qInfo("streaming over SABR");
  }
  p->seq = ++m_seq;
  { std::lock_guard<std::mutex> lk(m_lock); m_current = p; }
  const QString title = QString::fromUtf8(bt_video_field(p->video, "title"));
  m_title = title; m_channel = QString::fromUtf8(bt_video_field(p->video, "author"));
  emit titleChanged();
  const bt_format* vf = p->live ? nullptr : bt_video_format(p->video, p->videoIndex);
  const bt_format* af = !p->live && p->audioIndex >= 0 ? bt_video_format(p->video, p->audioIndex) : nullptr;
  m_live = p->live;
  m_audioOnly = p->audioOnly;
  m_thumbnail = QString::fromUtf8(bt_video_field(p->video, "thumbnail"));
  emit streamInfoChanged();
  if (QQmlEngine* e = qmlEngine(this))   // the share and download menu's video
    if (Downloads* d = e->singletonInstance<Downloads*>("BoxTube", "Downloads")) d->setVideo(p->own, af && af->audio_language ? QString::fromUtf8(af->audio_language) : QString(), p->live);
  {
    // Readable: "1080p60 · H.264 · 3.6 Mbps   Audio: Opus · 156 kbps"; average bitrates (size / length) where known.
    const double secs = atof(bt_video_field(p->video, "length_seconds") ? bt_video_field(p->video, "length_seconds") : "0");
    auto codec = [](const char* c) {
      const QString s = QString::fromUtf8(c);
      if (s.startsWith("avc1")) return QStringLiteral("H.264");
      if (s.startsWith("vp9") || s.startsWith("vp09")) return QStringLiteral("VP9");
      if (s.startsWith("av01")) return QStringLiteral("AV1");
      if (s.startsWith("opus")) return QStringLiteral("Opus");
      if (s.startsWith("mp4a")) return QStringLiteral("AAC");
      return s.section('.', 0, 0);
    };
    auto rate = [secs](const bt_format* f) {
      const double bps = f->content_length > 0 && secs > 0 ? f->content_length * 8.0 / secs : double(f->bitrate);
      return bps >= 1e6 ? QStringLiteral("%1 Mbps").arg(bps / 1e6, 0, 'f', 1) : QStringLiteral("%1 kbps").arg(qRound(bps / 1e3));
    };
    const QString dot = QStringLiteral(" \u00b7 ");
    if (p->audioOnly) m_streamBase = tr("Audio only") + dot + codec(af->codecs) + dot + rate(af);
    else {
      m_streamBase = p->live ? QStringLiteral("Live (HLS), up to %1p").arg(m_caps.maxHeight)
                             : QString::fromUtf8(vf->quality) + dot + codec(vf->codecs) + dot + rate(vf);
      if (af) m_streamBase += QStringLiteral("    Audio: ") + codec(af->codecs) + dot + rate(af);
    }
    if (p->sabr) m_streamBase += QStringLiteral("    SABR");
    m_decoder.clear();
    updateStreamInfo();
  }
  if (af) qInfo("audio: itag %d %s %lld bps%s%s", af->itag, af->codecs, af->bitrate, af->audio_track ? ", track " : "", af->audio_track ? af->audio_track_name : "");
  openStreams(p, start, same);
  readTracks();
  if (!same && m_subOn) {   // subtitles were on: again, in the language chosen, when this video has it
    const int pick = subtitleFor(m_subLang);
    if (pick >= 0) { setSubtitle(pick); m_subOn = true; }
  }
}

void PlayerItem::updateStreamInfo() {
  QString s = m_streamBase;
  if (!s.isEmpty() && !m_decoder.isEmpty()) {   // after the video part: "1080p60 · H.264 · 3.6 Mbps · hardware decoding"
    const int a = s.indexOf(QStringLiteral("    Audio:"));
    s.insert(a < 0 ? s.size() : a, QStringLiteral(" \u00b7 ") + m_decoder);
  }
  if (!s.isEmpty()) s += m_netInfo;
  if (s != m_streamInfo) { m_streamInfo = s; emit streamInfoChanged(); }
}

int PlayerItem::subtitleFor(const QString& lang) const {
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(const_cast<PlayerItem*>(this)->m_lock); p = m_current; }
  if (!p || lang.isEmpty()) return -1;
  int pick = -1;
  for (int i = 0; i < bt_video_caption_count(p->video); i++) {
    const bt_caption* c = bt_video_caption(p->video, i);
    if (QString::fromUtf8(c->language).section('-', 0, 0) == lang.section('-', 0, 0) && (pick < 0 || !c->automatic)) pick = i;
  }
  return pick;
}

void PlayerItem::toggleSubtitles() {
  if (m_subIndex >= 0) { setSubtitle(-1); return; }
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(m_lock); p = m_current; }
  if (!p || !bt_video_caption_count(p->video)) return;
  int pick = subtitleFor(m_subLang);
  if (pick < 0) pick = subtitleFor(QLocale::system().uiLanguages().value(0).section('-', 0, 0));
  for (int i = 0; pick < 0 && i < bt_video_caption_count(p->video); i++)   // the automatic track is in the spoken language
    if (bt_video_caption(p->video, i)->automatic) pick = subtitleFor(QString::fromUtf8(bt_video_caption(p->video, i)->language));
  if (pick < 0) pick = 0;
  setSubtitle(pick);
}

void PlayerItem::readTracks() {
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(m_lock); p = m_current; }
  m_qualities.clear(); m_audio.clear(); m_audioIndex = -1; m_subNames.clear(); m_playingQuality.clear();
  if (p && !p->live) {
    for (int i = int(p->ladder.size()) - 1; i >= 0; i--) m_qualities.push_back({p->ladder[i].height, QString::fromUtf8(p->ladder[i].label), beyond4K(p->ladder[i])});
    if (const bt_format* vf = bt_video_format(p->video, p->videoIndex)) m_playingQuality = QString::fromUtf8(vf->quality);
    const bt_format* af = bt_video_format(p->video, p->audioIndex);
    for (int i = 0; i < bt_video_format_count(p->video); i++) {
      const bt_format* f = bt_video_format(p->video, i);
      if (strncmp(f->mime, "audio/", 6) || !f->audio_track || f->content_length <= 0) continue;
      const QString lang = QString::fromUtf8(f->audio_language);
      bool seen = false;
      for (auto& a : m_audio) if (a.first == lang) seen = true;
      if (seen) continue;
      if (af && !strcmp(af->audio_language, f->audio_language)) m_audioIndex = int(m_audio.size());
      m_audio.push_back({lang, QString::fromUtf8(*f->audio_track_name ? f->audio_track_name : f->audio_language)});
    }
    if (m_audio.size() < 2) { m_audio.clear(); m_audioIndex = -1; }
  }
  if (p) for (int i = 0; i < bt_video_caption_count(p->video); i++) m_subNames << QString::fromUtf8(bt_video_caption(p->video, i)->name);
  emit tracksChanged();
}

QStringList PlayerItem::qualities() const {
  if (m_qualities.empty()) return {};
  QStringList l{tr("Auto"), tr("Audio only")};   // Audio only second: the list scrolls after a few heights
  for (auto& q : m_qualities) l << q.label;
  return l;
}
int PlayerItem::quality() const {
  if (m_wantAudioOnly) return 1;
  if (!chosenHeight()) return 0;
  for (size_t i = 0; i < m_qualities.size(); i++) if (m_qualities[i].height <= chosenHeight() && (m_onceHeight || !m_qualities[i].once)) return int(i) + 2;
  return 0;
}

std::vector<Rung> PlayerItem::ladder(const bt_video* v) const {
  DecodeCaps caps = m_caps;
  caps.hdr = hdrPossible() && hdr();
  Rung r[32];
  return {r, r + buildLadder(v, caps, r, 32)};
}

bool PlayerItem::screenGlows() const { return testScreen(1, screenHeadroom()) > 1; }
int PlayerItem::screenRows() const {
  const QScreen* s = window() ? window()->screen() : nullptr;
  // (The window's scale: on Wayland Qt gives a screen's own only as a whole number, 2 for 1.5.)
  return std::max(720, int(testScreen(0, s ? std::round(s->size().height() * window()->devicePixelRatio()) : m_caps.maxHeight)));
}

// For the log: what can be chosen for this video and why.
void PlayerItem::logOffer(const Playing& p) const {
  QByteArray l;
  for (auto r = p.ladder.rbegin(); r != p.ladder.rend(); ++r) l += (l.isEmpty() ? "" : ", ") + QByteArray(r->label) + " " + QByteArray(bt_video_format(p.video, r->index)->codecs).split('.').value(0) + (r->hardware ? "" : " in software");
  const QScreen* s = window() ? window()->screen() : nullptr;
  qInfo("screen: %s, %d rows, %.1f times white; HDR %s, %s; Auto up to %s", s ? qPrintable(s->name()) : "?", screenRows(), testScreen(1, screenHeadroom()),
        !hdrPossible() ? "not possible here" : hdr() ? "on" : "off", m_wantHdr < 0 ? "as the screen is" : "as chosen", p.ladder.empty() ? "-" : p.ladder[autoTop(p.ladder.data(), int(p.ladder.size()), screenRows())].label);
  qInfo("qualities: %s", l.constData());
}

void PlayerItem::setHdr(bool on) {
  if (on == hdr()) return;
  m_wantHdr = on;
  QSettings().setValue("player/hdr", on);
  bool playing;
  { std::lock_guard<std::mutex> lk(m_lock); playing = m_current != nullptr; }
  if (playing) reselect();
  emit tracksChanged();
}

void PlayerItem::reselect() {
  std::shared_ptr<Playing> cur;
  { std::lock_guard<std::mutex> lk(m_lock); cur = m_current; }
  if (!cur || cur->live) return;
  auto p = std::make_shared<Playing>();
  p->own = cur->own; p->video = cur->video; p->ladder = ladder(cur->video);   // HDR may have been turned on or off
  p->audioIndex = chooseAudio(p->video, m_audioLang.toUtf8().constData());
  p->audioOnly = m_wantAudioOnly && p->audioIndex >= 0;
  if (!p->audioOnly) {
    // Auto: from the quality playing, Abr goes on from there (from audio only: as when a video starts)
    p->rung = chosenHeight() || cur->rung < 0 || cur->rung > autoTop(cur->ladder.data(), int(cur->ladder.size()), screenRows()) ? pickRung(*p) : -1;
    for (int i = 0; p->rung < 0 && i < int(p->ladder.size()); i++) if (p->ladder[i].height == cur->ladder[cur->rung].height) p->rung = i;
    if (p->rung < 0) return;
    p->videoIndex = p->ladder[p->rung].index;
  }
  if (p->audioOnly == cur->audioOnly && p->videoIndex == cur->videoIndex && p->audioIndex == cur->audioIndex) { cur->ladder = p->ladder; cur->rung = p->rung; readTracks(); return; }
  play(p, m_position, true);
}

void PlayerItem::switchRung(int rung, const char* why) {
  std::shared_ptr<Playing> cur;
  { std::lock_guard<std::mutex> lk(m_lock); cur = m_current; }
  if (!cur || cur->live || cur->audioOnly || rung < 0 || rung >= int(cur->ladder.size()) || rung == cur->rung) return;
  auto p = std::make_shared<Playing>();
  p->own = cur->own; p->video = cur->video; p->ladder = cur->ladder;
  p->audioIndex = cur->audioIndex; p->rung = rung; p->videoIndex = p->ladder[rung].index;
  qInfo("quality: %s -> %s (%s)", cur->ladder[cur->rung].label, p->ladder[rung].label, why);
  play(p, m_position, true);
}

int PlayerItem::capRung(const Playing& p) const {
  const int n = int(p.ladder.size());
  const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
  double pw = width() * dpr, ph = height() * dpr;
  // Test hook: BOXTUBE_TEST_PLAYER=3840x2160 takes the player as that size (a large player without going fullscreen).
  static const QByteArray fake = qgetenv("BOXTUBE_TEST_PLAYER");
  if (!fake.isEmpty()) { pw = fake.split('x').value(0).toDouble(); ph = fake.split('x').value(1).toDouble(); }
  if (n == 0) return -1;
  const int top = autoTop(p.ladder.data(), n, screenRows());
  if (pw < 1 || ph < 1) return top;
  for (int i = 0; i < top; i++) {   // the picture at least as large as the player (2% for rounding): never enlarged
    const Rung& r = p.ladder[i];
    if (r.width > 0 && r.height > 0 && std::min(pw / r.width, ph / r.height) <= 1.02) return i;
  }
  return top;
}

int PlayerItem::pickRung(const Playing& p) const {
  const int n = int(p.ladder.size());
  if (!n) return -1;
  if (const int want = chosenHeight()) {   // chosen in the menu: that height, else the nearest below
    int k = 0;
    for (int i = 0; i < n; i++) if (p.ladder[i].height <= want && (m_onceHeight || !beyond4K(p.ladder[i]))) k = i;
    return k;
  }
  return m_abr.initial(p.ladder.data(), n, capRung(p), double(QDateTime::currentMSecsSinceEpoch()));
}

void PlayerItem::onAbrTick() {
  measure();
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(m_lock); p = m_current; }
  if (!p || p->live || p->rung < 0) { if (!m_netInfo.isEmpty()) { m_netInfo.clear(); updateStreamInfo(); } return; }
  Abr::Sample s;
  s.nowMs = double(QDateTime::currentMSecsSinceEpoch());
  s.stalled = m_cacheStalled;
  const double buf = m_cacheSec;
  s.bufferSec = buf;
  const int64_t d1 = m_dropVo, d2 = m_dropDec;
  s.dropped = d1 + d2;
  const Rung& cr = p->ladder[p->rung];
  if (m_lastPos >= 0 && m_position > m_lastPos && m_position - m_lastPos < 3) m_framesDue += (m_position - m_lastPos) * cr.fps;
  m_lastPos = m_position;
  s.frames = m_framesDue;
  m_net->totals(s.netBytes, s.netMs);
  const bool autoQuality = chosenHeight() == 0;   // (audio only has no rung: not here)
  s.playing = autoQuality && m_fileLoaded && !m_paused && !m_eof;   // chosen in the menu: measure only
  static const bool logAbr = qEnvironmentVariableIsSet("BOXTUBE_ABR_LOG");   // each second's measurements, for tuning
  if (logAbr) {
    const int64_t delayed = m_delayed, mistimed = m_mistimed;
    qInfo("abr: pos %.1f buf %.1f stalled %d net %lld B %lld ms est %.1f Mbps; dropped vo %lld dec %lld delayed %lld mistimed %lld due %.0f",
          m_position, buf, int(s.stalled), s.netBytes, s.netMs, m_abr.estimate() / 1e6, (long long)d1, (long long)d2, (long long)delayed, (long long)mistimed, m_framesDue);
  }
  std::string why;
  const int t = m_abr.tick(s, p->ladder.data(), int(p->ladder.size()), p->rung, capRung(*p), why);
  const double est = m_abr.estimate();
  const QString speed = est <= 0 ? tr("measuring") : est >= 1e6 ? QStringLiteral("%1 Mbps").arg(est / 1e6, 0, 'f', 1) : QStringLiteral("%1 kbps").arg(qRound(est / 1e3));
  m_netInfo = tr("    Network: %1 \u00b7 %2 s buffered").arg(speed).arg(qRound(buf));
  updateStreamInfo();
  if (autoQuality && t >= 0 && t != p->rung) switchRung(t, why.c_str());
}

void PlayerItem::setQuality(int index) {
  if (index < 0 || index > int(m_qualities.size()) + 1) return;
  m_wantAudioOnly = index == 1;   // for this video; the quality kept for the next videos stays
  if (!m_wantAudioOnly) {
    m_onceHeight = 0;
    if (index == 0) m_wantHeight = 0;
    else if (const Quality& q = m_qualities[index - 2]; q.once) m_onceHeight = q.height;
    else m_wantHeight = q.height;
  }
  reselect();
  emit tracksChanged();
}

void PlayerItem::setAudioTrack(int index) {
  if (index < 0 || index >= int(m_audio.size())) return;
  m_audioLang = m_audio[index].first;
  reselect();
}

void PlayerItem::setSubtitle(int index) {
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(m_lock); p = m_current; }
  const int ticket = ++m_subTicket;
  m_subText.clear();
  removeSubtitle();
  if (!p || index < 0 || index >= bt_video_caption_count(p->video)) { m_subIndex = -1; m_subOn = false; emit tracksChanged(); return; }
  m_subIndex = index; m_subOn = true;
  m_subLang = QString::fromUtf8(bt_video_caption(p->video, index)->language);
  emit tracksChanged();
  QPointer<PlayerItem> self(this);
  std::thread([self, p, index, ticket] {
    char* text = nullptr; size_t size = 0;
    const int rc = bt_caption_fetch(PlayerItem::core(), p->video, index, &text, &size);
    const QByteArray vtt = rc ? QByteArray() : QByteArray(text, int(size));
    const QString err = rc ? QString::fromUtf8(bt_last_error(PlayerItem::core())) : QString();
    bt_free(text);
    QMetaObject::invokeMethod(qApp, [self, ticket, vtt, err] {
      if (!self || ticket != self->m_subTicket) return;
      if (vtt.isEmpty()) { qWarning("subtitles: %s", qPrintable(err)); self->m_subIndex = -1; emit self->tracksChanged(); return; }
      self->m_subText = vtt;
      if (self->m_fileLoaded) self->addSubtitle();
    }, Qt::QueuedConnection);
  }).detach();
}

void PlayerItem::stop() {
  ++m_resolving;   // a resolve still running is dropped when it ends
  setBusy(false);
  reportStretch(false, true);
  m_report = Report();
  stopStreams();
  { std::lock_guard<std::mutex> lk(m_lock); m_current.reset(); }
  m_title.clear(); m_channel.clear(); emit titleChanged();
  m_streamBase.clear(); m_decoder.clear(); m_live = false; m_audioOnly = false; m_thumbnail.clear(); updateStreamInfo();
  m_subText.clear(); m_subIndex = -1; ++m_subTicket;
  setSponsor(QString(), 0);
  readTracks();
  setStatus(QString());
}

QString Links::videoId(const QString& linkOrId) const {
  QString id; double start = 0;
  return parseLink(linkOrId, id, start) ? id : QString();
}

bool Links::ctrlHeld() const { return QGuiApplication::keyboardModifiers().testFlag(Qt::ControlModifier); }
bool Links::isLink(const QString& text) const {
  QString id; double start = 0;
  const QString s = text.trimmed();
  return (s.contains(QLatin1String("youtube.com/")) || s.contains(QLatin1String("youtu.be/"))) && parseLink(s, id, start);
}

void PlayerItem::seek(double seconds) {
  m_abr.seeked(double(QDateTime::currentMSecsSinceEpoch()));
  seekTo(seconds);
}

void PlayerItem::setMuted(bool on) {
  if (on != m_muted) { m_muted = on; emit volumeChanged(); }
  applyMute();
}

void PlayerItem::setPreferredHeight(int h) {
  if (h < 0 || h == m_wantHeight) return;
  m_wantHeight = h;
  bool playing;
  { std::lock_guard<std::mutex> lk(m_lock); playing = m_current != nullptr; }
  if (playing) reselect();
  emit tracksChanged();
}

void PlayerItem::reportProgress() {
  Report& r = m_report;
  if (!r.p || m_paused) return;
  const double pos = m_position;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (!r.started) {
    if (pos <= 0) return;
    r.started = true; r.from = r.last = pos; r.sentMs = now;
    std::shared_ptr<Playing> p = r.p;
    std::thread([p] { if (bt_report_start(PlayerItem::core(), p->video)) qInfo("viewing report: %s", bt_last_error(PlayerItem::core())); }).detach();
    return;
  }
  if (pos < r.last - 1 || pos > r.last + 3) { reportStretch(false, false); r.from = pos; }   // a seek ends a stretch
  r.last = pos;
  if (now - r.sentMs >= 30000) reportStretch(false, false);
}

// The stretch played since the last report [from, last]; final when this viewing is over.
void PlayerItem::reportStretch(bool paused, bool final) {
  Report& r = m_report;
  if (!r.p || !r.started) return;
  const double from = r.from, to = r.last;
  r.from = r.last; r.sentMs = QDateTime::currentMSecsSinceEpoch();
  if (to <= from && !final) return;
  std::shared_ptr<Playing> p = r.p;
  std::thread([p, from, to, paused, final] {
    if (bt_report_watched(PlayerItem::core(), p->video, from, to, to, paused, final)) qInfo("viewing report: %s", bt_last_error(PlayerItem::core()));
  }).detach();
  if (final) r.started = false;
}
