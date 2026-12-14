#include "mpvitem.h"
#include <QDateTime>
#include "videorenderer.h"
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
#include <QtGlobal>
#include <mpv/client.h>
#include <mpv/stream_cb.h>
#include <cstring>
#include <thread>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <objbase.h>
#endif

bt_core* g_btCore = nullptr;   // set by main()
bt_core* MpvItem::core() { return g_btCore; }
MpvCore::~MpvCore() {
  if (!handle) return;
#ifdef Q_OS_WIN
  // mpv 0.42 closes an open audio output on the thread that destroys the player, and its WASAPI output then ends COM
  // there (CoUninitialize) though it began it on a thread of mpv's own. That took away COM from this thread, which Qt
  // uses: after two players the system unloaded libraries Qt still held, and the app crashed on closing. So COM is
  // begun once more here for mpv to end. With no audio output open nothing ends it, which costs nothing. (Asking mpv
  // whether one is open would wait for a player busy opening its video: 8 s on closing in the first second.)
  if (CoInitializeEx(nullptr, COINIT_MULTITHREADED) == RPC_E_CHANGED_MODE) CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
#endif
  mpv_terminate_destroy(handle);
}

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

// ---- stream protocol: bt://<seq>/v and bt://<seq>/a read through the core's read-ahead stream
struct Cookie { std::shared_ptr<Playing> playing; bt_stream* stream; std::shared_ptr<NetStats> net; };   // net: video streams
int64_t readFn(void* c, char* buf, uint64_t n) {
  const long long r = bt_stream_read(((Cookie*)c)->stream, buf, (long long)n);
  if (r < 0) qWarning("media read failed: %s", bt_last_error(MpvItem::core()));
  return r;
}
int64_t seekFn(void* c, int64_t pos) { const long long r = bt_stream_seek(((Cookie*)c)->stream, pos); return r < 0 ? MPV_ERROR_GENERIC : r; }
int64_t sizeFn(void* c) { return bt_stream_size(((Cookie*)c)->stream); }
void cancelFn(void* c) { qInfo("media stream cancelled"); bt_stream_cancel(((Cookie*)c)->stream); }
void closeFn(void* c) { Cookie* k = (Cookie*)c; if (k->net) k->net->remove(k->stream); bt_stream_close(k->stream); delete k; }

void onWakeup(void* item) { QMetaObject::invokeMethod((MpvItem*)item, "onMpvEvents", Qt::QueuedConnection); }

}  // namespace

// Everything sent to mpv from the GUI thread is asynchronous: the synchronous calls wait while mpv opens a video.
static void setString(mpv_handle* h, const char* name, const char* value) { mpv_set_property_async(h, 0, name, MPV_FORMAT_STRING, &value); }

MpvItem::MpvItem(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents);
  static const DecodeCaps caps = [] {   // once for the app: every tab's player makes its own MpvItem
    QScreen* sc = QGuiApplication::primaryScreen();
    return probeDecodeCaps(sc ? int(sc->size().height() * sc->devicePixelRatio()) : 1080);
  }();
  m_caps = caps;
  qInfo("hardware decoders: AV1 %s, VP9 %s; video up to %dp", m_caps.av1Hardware ? "yes" : "no", m_caps.vp9Hardware ? "yes" : "no", m_caps.maxHeight);
  m_core = std::make_shared<MpvCore>();
  m_core->handle = m_mpv = mpv_create();
  if (!m_mpv) qFatal("libmpv: mpv_create failed");
  const char* opts[][2] = {{"vo", "libmpv"}, {"hwdec", "auto-safe"}, {"terminal", "no"}, {"input-default-bindings", "no"},
                           {"input-vo-keyboard", "no"}, {"cache", "yes"}, {"demuxer-max-bytes", "64MiB"}, {"demuxer-max-back-bytes", "16MiB"},
                           {"keep-open", "yes"}, {"idle", "yes"}, {"audio-client-name", "BoxTube"}};
  for (auto& o : opts) mpv_set_option_string(m_mpv, o[0], o[1]);
  if (mpv_initialize(m_mpv) < 0) qFatal("libmpv: mpv_initialize failed");
  mpv_stream_cb_add_ro(m_mpv, "bt", this, &MpvItem::openStream);
  mpv_request_log_messages(m_mpv, "warn");
  mpv_observe_property(m_mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
  mpv_observe_property(m_mpv, 0, "duration", MPV_FORMAT_DOUBLE);
  mpv_observe_property(m_mpv, 0, "pause", MPV_FORMAT_FLAG);
  mpv_observe_property(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE);
  mpv_observe_property(m_mpv, 0, "mute", MPV_FORMAT_FLAG);
  mpv_observe_property(m_mpv, 0, "hwdec-current", MPV_FORMAT_STRING);
  mpv_observe_property(m_mpv, 0, "eof-reached", MPV_FORMAT_FLAG);   // keep-open: the end pauses here instead of ending the file
  mpv_observe_property(m_mpv, 0, "paused-for-cache", MPV_FORMAT_FLAG);
  mpv_observe_property(m_mpv, 0, "demuxer-cache-duration", MPV_FORMAT_DOUBLE);
  mpv_observe_property(m_mpv, 0, "frame-drop-count", MPV_FORMAT_INT64);
  mpv_observe_property(m_mpv, 0, "decoder-frame-drop-count", MPV_FORMAT_INT64);
  if (qEnvironmentVariableIsSet("BOXTUBE_ABR_LOG")) {
    mpv_observe_property(m_mpv, 0, "vo-delayed-frame-count", MPV_FORMAT_INT64);
    mpv_observe_property(m_mpv, 0, "mistimed-frame-count", MPV_FORMAT_INT64);
  }
  mpv_set_wakeup_callback(m_mpv, onWakeup, this);
  m_net = std::make_shared<NetStats>();
  connect(&m_abrTimer, &QTimer::timeout, this, &MpvItem::onAbrTick);
  m_abrTimer.start(1000);
}

MpvItem::~MpvItem() {
  mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
  // m_core goes when the render context, if any, has been freed on the render thread
}

QSGNode* MpvItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
  const QSize px = (size() * window()->effectiveDevicePixelRatio()).toSize();
  if (!m_renderer && !m_noRenderer) {
    m_renderer = VideoRenderer::create(window(), m_core);
    if (!m_renderer) {
      m_noRenderer = true;
      QMetaObject::invokeMethod(this, [this] { setStatus(tr("Video output is not available with this graphics API")); }, Qt::QueuedConnection);
    }
  }
  if (!m_renderer || px.isEmpty()) { delete old; return nullptr; }
  auto* node = static_cast<QSGSimpleTextureNode*>(old);
  if (!node) { node = new QSGSimpleTextureNode; node->setFiltering(QSGTexture::Linear); }
  m_renderer->updateNode(node, px);
  node->setRect(boundingRect());
  return node;
}

void MpvItem::geometryChange(const QRectF& now, const QRectF& before) {
  QQuickItem::geometryChange(now, before);
  if (now.size() != before.size()) m_abr.resized(double(QDateTime::currentMSecsSinceEpoch()));
}

void MpvItem::releaseResources() {
  // Leaving the window: free the render context on the render thread.
  struct Drop : QRunnable { QPointer<VideoRenderer> r; void run() override { delete r.data(); } };
  if (m_renderer && window()) { auto* job = new Drop; job->r = m_renderer; window()->scheduleRenderJob(job, QQuickWindow::NoStage); }
  m_renderer = nullptr;
  m_noRenderer = false;
}

void MpvItem::open(const QString& linkOrId) {
  QString id; double start = 0;
  if (!parseLink(linkOrId, id, start)) { setStatus(tr("Not a YouTube link or video id")); return; }
  m_openPaused = false;
  load(id, start);
}

void MpvItem::openAt(const QString& videoId, double seconds, bool paused) {
  m_openPaused = paused;
  load(videoId, std::max(0.0, seconds));
}

void MpvItem::load(const QString& id, double start) {
  const int ticket = ++m_resolving;
  setBusy(true); setStatus(tr("Loading"));
  setSponsor(QString(), 0);
  QPointer<MpvItem> self(this);
  const QByteArray idUtf8 = id.toUtf8();
  const QByteArray sponsorWanted = SponsorBlock::wanted().toUtf8();   // "" when SponsorBlock is off
  std::thread([self, ticket, idUtf8, start, sponsorWanted] {
    bt_video* v = nullptr;
    const int rc = bt_resolve(MpvItem::core(), idUtf8.constData(), nullptr, &v);
    const QString err = rc ? QString::fromUtf8(bt_last_error(MpvItem::core())) : QString();
    const bool live = v && !strcmp(bt_video_field(v, "live"), "1");
    const double length = v ? atof(bt_video_field(v, "length_seconds")) : 0;
    QMetaObject::invokeMethod(qApp, [self, ticket, v, err, start] {
      if (!self || ticket != self->m_resolving) { bt_video_free(v); return; }   // window gone, or a newer request
      self->setBusy(false);
      if (!v) { self->setStatus(err); return; }
      auto p = std::make_shared<Playing>();
      p->own.reset(v, bt_video_free); p->video = v;
      p->live = !strcmp(bt_video_field(v, "live"), "1") && *bt_video_field(v, "hls");
      self->m_audioLang.clear();   // each video starts in its original language
      // and with its video, unless the setting "playback/audioOnly" (AudioOnlyChoice.qml) says audio only
      const bool audioOnly = QSettings().value("playback/audioOnly", false).toBool();
      if (!p->live) {
        Rung r[32];
        p->ladder.assign(r, r + buildLadder(v, self->m_caps, r, 32));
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
    if (bt_sponsor_segments(MpvItem::core(), idUtf8.constData(), sponsorWanted.constData(), &text)) {
      qInfo("SponsorBlock: %s", bt_last_error(MpvItem::core()));
      return;
    }
    const QString lines = QString::fromUtf8(text);
    bt_free(text);
    QMetaObject::invokeMethod(qApp, [self, ticket, lines, length] {
      if (self && ticket == self->m_resolving) self->setSponsor(lines, length);
    }, Qt::QueuedConnection);
  }).detach();
}

void MpvItem::setSponsor(const QString& text, double length) {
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
void MpvItem::sponsorTick(double prev, double pos) {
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
    const QByteArray to = QByteArray::number(s.end, 'f', 3);
    const char* cmd[] = {"seek", to.constData(), "absolute", nullptr};
    mpv_command_async(m_mpv, 0, cmd);
    emit sponsorSkipped(SponsorBlock::label(s.category));
  }
  if (mute != m_sponsorMuted) { qInfo("SponsorBlock: %s at %.1f s", mute ? "muting" : "sound back", pos); m_sponsorMuted = mute; applyMute(); }
}

void MpvItem::undoSponsorSkip() {
  if (m_lastSkipped < 0 || m_lastSkipped >= int(m_stretches.size())) return;
  Stretch& s = m_stretches[m_lastSkipped];
  s.kept = true;
  seek(s.start);
}

void MpvItem::applyMute() {   // the person's mute, or a SponsorBlock mute stretch
  int f = m_muted || m_sponsorMuted ? 1 : 0;
  mpv_set_property_async(m_mpv, 0, "mute", MPV_FORMAT_FLAG, &f);
}

void MpvItem::play(std::shared_ptr<Playing> p, double start, bool same) {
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
    qInfo("quality: playing %s %s (%s); player %.0fx%.0f px, fills at %s; network %.1f Mbps", p->ladder[p->rung].label,
          bt_video_format(p->video, p->videoIndex)->codecs, p->ladder[p->rung].hardware ? "hardware" : "software",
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
  const QByteArray base = "bt://" + QByteArray::number(p->seq);
  if (af && !p->audioOnly) mpv_set_option_string(m_mpv, "audio-files", (base + "/a").constData());
  else { const char* clr[] = {"change-list", "audio-files", "clr", "", nullptr}; mpv_command_async(m_mpv, 0, clr); }   // "" would be one empty file
  // Over SABR, read ahead 60 s at most: one answer carries both tracks, and mpv would otherwise read the small audio
  // file far ahead of the video (64 MB of it), each request for it bringing video the feed does not keep.
  static const QByteArray cacheSecs = [this] { char* s = mpv_get_property_string(m_mpv, "cache-secs"); const QByteArray r = s ? s : "3600"; mpv_free(s); return r; }();
  mpv_set_option_string(m_mpv, "cache-secs", p->sabr ? "60" : cacheSecs.constData());
  mpv_set_option_string(m_mpv, "start", start > 0 && !p->live ? QByteArray::number(start, 'f', 3).constData() : "none");
  const QByteArray url = base + (p->live ? "/live" : p->audioOnly ? "/a" : "/v");
  const char* cmd[] = {"loadfile", url.constData(), "replace", nullptr};
  mpv_command_async(m_mpv, 0, cmd);
  if (!same) { setString(m_mpv, "pause", m_openPaused ? "yes" : "no"); m_openPaused = false; }
  setStatus(tr("Loading"));
  readTracks();
  if (!same && m_subOn) {   // subtitles were on: again, in the language chosen, when this video has it
    const int pick = subtitleFor(m_subLang);
    if (pick >= 0) { setSubtitle(pick); m_subOn = true; }
  }
}

void MpvItem::updateStreamInfo() {
  QString s = m_streamBase;
  if (!s.isEmpty() && !m_decoder.isEmpty()) {   // after the video part: "1080p60 · H.264 · 3.6 Mbps · hardware decoding"
    const int a = s.indexOf(QStringLiteral("    Audio:"));
    s.insert(a < 0 ? s.size() : a, QStringLiteral(" \u00b7 ") + m_decoder);
  }
  if (!s.isEmpty()) s += m_netInfo;
  if (s != m_streamInfo) { m_streamInfo = s; emit streamInfoChanged(); }
}

int MpvItem::subtitleFor(const QString& lang) const {
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(const_cast<MpvItem*>(this)->m_lock); p = m_current; }
  if (!p || lang.isEmpty()) return -1;
  int pick = -1;
  for (int i = 0; i < bt_video_caption_count(p->video); i++) {
    const bt_caption* c = bt_video_caption(p->video, i);
    if (QString::fromUtf8(c->language).section('-', 0, 0) == lang.section('-', 0, 0) && (pick < 0 || !c->automatic)) pick = i;
  }
  return pick;
}

void MpvItem::toggleSubtitles() {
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

void MpvItem::readTracks() {
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(m_lock); p = m_current; }
  m_qualities.clear(); m_audio.clear(); m_audioIndex = -1; m_subNames.clear(); m_playingQuality.clear();
  if (p && !p->live) {
    for (int i = int(p->ladder.size()) - 1; i >= 0; i--) m_qualities.push_back({p->ladder[i].height, QString::fromUtf8(p->ladder[i].label)});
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

QStringList MpvItem::qualities() const {
  if (m_qualities.empty()) return {};
  QStringList l{tr("Auto"), tr("Audio only")};   // Audio only second: the list scrolls after a few heights
  for (auto& q : m_qualities) l << q.second;
  return l;
}
int MpvItem::quality() const {
  if (m_wantAudioOnly) return 1;
  if (!m_wantHeight) return 0;
  for (size_t i = 0; i < m_qualities.size(); i++) if (m_qualities[i].first <= m_wantHeight) return int(i) + 2;
  return 0;
}

void MpvItem::reselect() {
  std::shared_ptr<Playing> cur;
  { std::lock_guard<std::mutex> lk(m_lock); cur = m_current; }
  if (!cur || cur->live) return;
  auto p = std::make_shared<Playing>();
  p->own = cur->own; p->video = cur->video; p->ladder = cur->ladder;
  p->audioIndex = chooseAudio(p->video, m_audioLang.toUtf8().constData());
  p->audioOnly = m_wantAudioOnly && p->audioIndex >= 0;
  if (!p->audioOnly) {
    // Auto: from the quality playing, Abr goes on from there (from audio only: as when a video starts)
    p->rung = m_wantHeight || cur->rung < 0 ? pickRung(*p) : cur->rung;
    if (p->rung < 0) return;
    p->videoIndex = p->ladder[p->rung].index;
  }
  if (p->audioOnly == cur->audioOnly && p->videoIndex == cur->videoIndex && p->audioIndex == cur->audioIndex) { readTracks(); return; }
  play(p, m_position, true);
}

void MpvItem::switchRung(int rung, const char* why) {
  std::shared_ptr<Playing> cur;
  { std::lock_guard<std::mutex> lk(m_lock); cur = m_current; }
  if (!cur || cur->live || cur->audioOnly || rung < 0 || rung >= int(cur->ladder.size()) || rung == cur->rung) return;
  auto p = std::make_shared<Playing>();
  p->own = cur->own; p->video = cur->video; p->ladder = cur->ladder;
  p->audioIndex = cur->audioIndex; p->rung = rung; p->videoIndex = p->ladder[rung].index;
  qInfo("quality: %s -> %s (%s)", cur->ladder[cur->rung].label, p->ladder[rung].label, why);
  play(p, m_position, true);
}

int MpvItem::capRung(const Playing& p) const {
  const int n = int(p.ladder.size());
  const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
  double pw = width() * dpr, ph = height() * dpr;
  // Test hook: BOXTUBE_TEST_PLAYER=3840x2160 takes the player as that size (a large player without going fullscreen).
  static const QByteArray fake = qgetenv("BOXTUBE_TEST_PLAYER");
  if (!fake.isEmpty()) { pw = fake.split('x').value(0).toDouble(); ph = fake.split('x').value(1).toDouble(); }
  if (n == 0 || pw < 1 || ph < 1) return n - 1;
  for (int i = 0; i < n; i++) {   // the picture at least as large as the player (2% for rounding): never enlarged
    const Rung& r = p.ladder[i];
    if (r.width > 0 && r.height > 0 && std::min(pw / r.width, ph / r.height) <= 1.02) return i;
  }
  return n - 1;
}

int MpvItem::pickRung(const Playing& p) const {
  const int n = int(p.ladder.size());
  if (!n) return -1;
  if (m_wantHeight) {   // chosen in the menu: that height, else the nearest below
    int k = 0;
    for (int i = 0; i < n; i++) if (p.ladder[i].height <= m_wantHeight) k = i;
    return k;
  }
  return m_abr.initial(p.ladder.data(), n, capRung(p), double(QDateTime::currentMSecsSinceEpoch()));
}

void MpvItem::onAbrTick() {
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
  const bool autoQuality = m_wantHeight == 0;   // (audio only has no rung: not here)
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

void MpvItem::setQuality(int index) {
  if (index < 0 || index > int(m_qualities.size()) + 1) return;
  m_wantAudioOnly = index == 1;   // for this video; the quality kept for the next videos stays
  if (!m_wantAudioOnly) m_wantHeight = index == 0 ? 0 : m_qualities[index - 2].first;
  reselect();
  emit tracksChanged();
}

void MpvItem::setAudioTrack(int index) {
  if (index < 0 || index >= int(m_audio.size())) return;
  m_audioLang = m_audio[index].first;
  reselect();
}

void MpvItem::setSubtitle(int index) {
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(m_lock); p = m_current; }
  const int ticket = ++m_subTicket;
  m_subText.clear();
  setString(m_mpv, "sid", "no");
  const char* clr[] = {"sub-remove", nullptr};
  mpv_command_async(m_mpv, 0, clr);
  if (!p || index < 0 || index >= bt_video_caption_count(p->video)) { m_subIndex = -1; m_subOn = false; emit tracksChanged(); return; }
  m_subIndex = index; m_subOn = true;
  m_subLang = QString::fromUtf8(bt_video_caption(p->video, index)->language);
  emit tracksChanged();
  QPointer<MpvItem> self(this);
  std::thread([self, p, index, ticket] {
    char* text = nullptr; size_t size = 0;
    const int rc = bt_caption_fetch(MpvItem::core(), p->video, index, &text, &size);
    const QByteArray vtt = rc ? QByteArray() : QByteArray(text, int(size));
    const QString err = rc ? QString::fromUtf8(bt_last_error(MpvItem::core())) : QString();
    bt_free(text);
    QMetaObject::invokeMethod(qApp, [self, ticket, vtt, err] {
      if (!self || ticket != self->m_subTicket) return;
      if (vtt.isEmpty()) { qWarning("subtitles: %s", qPrintable(err)); self->m_subIndex = -1; emit self->tracksChanged(); return; }
      self->m_subText = vtt;
      if (self->m_fileLoaded) self->addSubtitle();
    }, Qt::QueuedConnection);
  }).detach();
}

void MpvItem::addSubtitle() {
  if (m_subText.isEmpty()) return;
  const QByteArray src = "memory://" + m_subText;
  const char* cmd[] = {"sub-add", src.constData(), "select", nullptr};
  mpv_command_async(m_mpv, 0, cmd);
}

void MpvItem::setSubtitleLift(double f) {
  if (f == m_subLift) return;
  m_subLift = f;
  // sub-margin-y counts in a 720-line frame; mpv keeps its own 22 at the bottom
  const QByteArray m = QByteArray::number(22 + int(f * 720));
  setString(m_mpv, "sub-margin-y", m.constData());
  emit speedChanged();
}

void MpvItem::setSpeed(double s) {
  if (s < 0.25 || s > 2 || s == m_speed) return;
  m_speed = s;
  mpv_set_property_async(m_mpv, 0, "speed", MPV_FORMAT_DOUBLE, &s);
  emit speedChanged();
}

int MpvItem::openStream(void* user, char* uri, mpv_stream_cb_info* info) {
  MpvItem* self = (MpvItem*)user;
  const QByteArray u(uri);   // bt://<seq>/v or /a
  const int slash = u.lastIndexOf('/');
  const int seq = u.mid(5, slash - 5).toInt();
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(self->m_lock); p = self->m_current; }
  if (!p || p->seq != seq) return MPV_ERROR_LOADING_FAILED;
  if (u.endsWith("/live")) {   // endless and not seekable: no seek or size callbacks
    bt_stream* s = bt_live_open(core(), p->video, self->m_caps.maxHeight);
    if (!s) return MPV_ERROR_LOADING_FAILED;
    info->cookie = new Cookie{p, s, nullptr};
    info->read_fn = readFn; info->close_fn = closeFn; info->cancel_fn = cancelFn;
    return 0;
  }
  const bool video = !u.endsWith("/a");
  const bt_format* f = bt_video_format(p->video, video ? p->videoIndex : p->audioIndex);
  if (!f) return MPV_ERROR_LOADING_FAILED;
  bt_stream* s = p->sabr ? bt_sabr_stream_open(core(), p->video, bt_video_format(p->video, p->videoIndex), bt_video_format(p->video, p->audioIndex), video ? 0 : 1, 4 << 20)
                         : bt_stream_open(core(), p->video, f, 4 << 20);
  if (!s) { qWarning("media stream: %s", bt_last_error(core())); return MPV_ERROR_LOADING_FAILED; }
  if (video) self->m_net->add(s);
  info->cookie = new Cookie{p, s, video ? self->m_net : nullptr};
  info->read_fn = readFn; info->seek_fn = seekFn; info->size_fn = sizeFn; info->close_fn = closeFn; info->cancel_fn = cancelFn;
  return 0;
}

void MpvItem::stop() {
  ++m_resolving;   // a resolve still running is dropped when it ends
  setBusy(false);
  reportStretch(false, true);
  m_report = Report();
  const char* cmd[] = {"stop", nullptr};
  mpv_command_async(m_mpv, 0, cmd);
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

void MpvItem::setLoop(bool on) {
  if (on == m_loop) return;
  m_loop = on;
  setString(m_mpv, "loop-file", on ? "inf" : "no");
  emit loopChanged();
}

void MpvItem::togglePause() {
  const char* cmd[] = {"cycle", "pause", nullptr};
  mpv_command_async(m_mpv, 0, cmd);
}

void MpvItem::seek(double seconds) {
  m_abr.seeked(double(QDateTime::currentMSecsSinceEpoch()));
  const QByteArray s = QByteArray::number(seconds, 'f', 3);
  const char* cmd[] = {"seek", s.constData(), "absolute", nullptr};
  mpv_command_async(m_mpv, 0, cmd);
}

void MpvItem::setVolume(double v) {
  v = std::clamp(v, 0.0, 100.0);
  mpv_set_property_async(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE, &v);
}

void MpvItem::setMuted(bool on) {
  if (on != m_muted) { m_muted = on; emit volumeChanged(); }
  applyMute();
}

void MpvItem::frameStep(int direction) {
  const char* cmd[] = {direction < 0 ? "frame-back-step" : "frame-step", nullptr};
  mpv_command_async(m_mpv, 0, cmd);
}

void MpvItem::setPreferredHeight(int h) {
  if (h < 0 || h == m_wantHeight) return;
  m_wantHeight = h;
  bool playing;
  { std::lock_guard<std::mutex> lk(m_lock); playing = m_current != nullptr; }
  if (playing) reselect();
  emit tracksChanged();
}

void MpvItem::reportProgress() {
  Report& r = m_report;
  if (!r.p || m_paused) return;
  const double pos = m_position;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (!r.started) {
    if (pos <= 0) return;
    r.started = true; r.from = r.last = pos; r.sentMs = now;
    std::shared_ptr<Playing> p = r.p;
    std::thread([p] { if (bt_report_start(MpvItem::core(), p->video)) qInfo("viewing report: %s", bt_last_error(MpvItem::core())); }).detach();
    return;
  }
  if (pos < r.last - 1 || pos > r.last + 3) { reportStretch(false, false); r.from = pos; }   // a seek ends a stretch
  r.last = pos;
  if (now - r.sentMs >= 30000) reportStretch(false, false);
}

// The stretch played since the last report [from, last]; final when this viewing is over.
void MpvItem::reportStretch(bool paused, bool final) {
  Report& r = m_report;
  if (!r.p || !r.started) return;
  const double from = r.from, to = r.last;
  r.from = r.last; r.sentMs = QDateTime::currentMSecsSinceEpoch();
  if (to <= from && !final) return;
  std::shared_ptr<Playing> p = r.p;
  std::thread([p, from, to, paused, final] {
    if (bt_report_watched(MpvItem::core(), p->video, from, to, to, paused, final)) qInfo("viewing report: %s", bt_last_error(MpvItem::core()));
  }).detach();
  if (final) r.started = false;
}

void MpvItem::onMpvEvents() {
  for (;;) {
    mpv_event* ev = mpv_wait_event(m_mpv, 0);
    if (ev->event_id == MPV_EVENT_NONE) break;
    switch (ev->event_id) {
      case MPV_EVENT_PROPERTY_CHANGE: {
        mpv_event_property* pr = (mpv_event_property*)ev->data;
        const bool has = pr->format != MPV_FORMAT_NONE && pr->data;
        if (!strcmp(pr->name, "time-pos")) {
          const double prev = m_position;
          m_position = has ? *(double*)pr->data : 0; emit positionChanged();
          if (has) { reportProgress(); if (!m_stretches.empty()) sponsorTick(prev, m_position); }
        }
        else if (!strcmp(pr->name, "duration")) { m_duration = has ? *(double*)pr->data : 0; emit durationChanged(); }
        else if (!strcmp(pr->name, "pause")) { m_paused = has && *(int*)pr->data; emit pausedChanged(); if (m_paused) reportStretch(true, false); }
        else if (!strcmp(pr->name, "volume")) { if (has) { m_volume = *(double*)pr->data; emit volumeChanged(); } }
        else if (!strcmp(pr->name, "mute")) { if (has && !m_sponsorMuted) { m_muted = *(int*)pr->data; emit volumeChanged(); } }   // not a SponsorBlock mute
        else if (!strcmp(pr->name, "hwdec-current") && has) {
          qInfo("decoder: %s", *(char**)pr->data);
          const QString d = QString::fromUtf8(*(char**)pr->data);
          m_decoder = d.isEmpty() || d == "no" ? QStringLiteral("software decoding") : QStringLiteral("hardware decoding");
          updateStreamInfo();
        }
        else if (!strcmp(pr->name, "paused-for-cache")) m_cacheStalled = has && *(int*)pr->data;
        else if (!strcmp(pr->name, "demuxer-cache-duration")) m_cacheSec = has ? *(double*)pr->data : 0;
        else if (!strcmp(pr->name, "frame-drop-count")) m_dropVo = has ? *(int64_t*)pr->data : 0;
        else if (!strcmp(pr->name, "decoder-frame-drop-count")) m_dropDec = has ? *(int64_t*)pr->data : 0;
        else if (!strcmp(pr->name, "vo-delayed-frame-count")) m_delayed = has ? *(int64_t*)pr->data : 0;
        else if (!strcmp(pr->name, "mistimed-frame-count")) m_mistimed = has ? *(int64_t*)pr->data : 0;
        else if (!strcmp(pr->name, "eof-reached")) {
          const bool eof = has && *(int*)pr->data;
          if (eof && !m_eof && m_current) { reportStretch(false, true); emit ended(); }
          m_eof = eof;
        }
        break;
      }
      case MPV_EVENT_FILE_LOADED: setStatus(QString()); m_fileLoaded = true; addSubtitle(); break;   // a new file drops added subtitles
      case MPV_EVENT_END_FILE: {
        mpv_event_end_file* e = (mpv_event_end_file*)ev->data;
        if (e->reason == MPV_END_FILE_REASON_EOF) reportStretch(false, true);
        if (e->reason == MPV_END_FILE_REASON_ERROR) setStatus(tr("Playback failed: %1").arg(QString::fromUtf8(mpv_error_string(e->error))));
        break;
      }
      case MPV_EVENT_LOG_MESSAGE: {
        mpv_event_log_message* m = (mpv_event_log_message*)ev->data;
        qWarning("mpv [%s] %s", m->prefix, QByteArray(m->text).trimmed().constData());
        break;
      }
      default: break;
    }
  }
}
