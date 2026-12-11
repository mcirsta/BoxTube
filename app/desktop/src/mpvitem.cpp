#include "mpvitem.h"
#include <QDateTime>
#include "videorenderer.h"
#include <QGuiApplication>
#include <QMetaObject>
#include <QPointer>
#include <QRegularExpression>
#include <QQuickWindow>
#include <QRunnable>
#include <QSGSimpleTextureNode>
#include <QScreen>
#include <QtGlobal>
#include <mpv/client.h>
#include <mpv/stream_cb.h>
#include <cstring>
#include <thread>

bt_core* g_btCore = nullptr;   // set by main()
bt_core* MpvItem::core() { return g_btCore; }
MpvCore::~MpvCore() { if (handle) mpv_terminate_destroy(handle); }

struct Playing {
  bt_video* video = nullptr;
  int videoIndex = -1, audioIndex = -1, seq = 0;
  bool live = false;   // bt://<seq>/live: the core joins the broadcast's HLS segments (bt_live_open)
  ~Playing() { bt_video_free(video); }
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
struct Cookie { std::shared_ptr<Playing> playing; bt_stream* stream; };
int64_t readFn(void* c, char* buf, uint64_t n) { return bt_stream_read(((Cookie*)c)->stream, buf, (long long)n); }
int64_t seekFn(void* c, int64_t pos) { const long long r = bt_stream_seek(((Cookie*)c)->stream, pos); return r < 0 ? MPV_ERROR_GENERIC : r; }
int64_t sizeFn(void* c) { return bt_stream_size(((Cookie*)c)->stream); }
void cancelFn(void* c) { bt_stream_cancel(((Cookie*)c)->stream); }
void closeFn(void* c) { Cookie* k = (Cookie*)c; bt_stream_close(k->stream); delete k; }

void onWakeup(void* item) { QMetaObject::invokeMethod((MpvItem*)item, "onMpvEvents", Qt::QueuedConnection); }

}  // namespace

MpvItem::MpvItem(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents);
  QScreen* sc = QGuiApplication::primaryScreen();
  m_caps = probeDecodeCaps(sc ? int(sc->size().height() * sc->devicePixelRatio()) : 1080);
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
  mpv_observe_property(m_mpv, 0, "hwdec-current", MPV_FORMAT_STRING);
  mpv_observe_property(m_mpv, 0, "eof-reached", MPV_FORMAT_FLAG);   // keep-open: the end pauses here instead of ending the file
  mpv_set_wakeup_callback(m_mpv, onWakeup, this);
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
  const int ticket = ++m_resolving;
  setBusy(true); setStatus(tr("Loading"));
  QPointer<MpvItem> self(this);
  const QByteArray idUtf8 = id.toUtf8();
  std::thread([self, ticket, idUtf8, start] {
    bt_video* v = nullptr;
    const int rc = bt_resolve(MpvItem::core(), idUtf8.constData(), nullptr, &v);
    const QString err = rc ? QString::fromUtf8(bt_last_error(MpvItem::core())) : QString();
    QMetaObject::invokeMethod(qApp, [self, ticket, v, err, start] {
      if (!self || ticket != self->m_resolving) { bt_video_free(v); return; }   // window gone, or a newer request
      self->setBusy(false);
      if (!v) { self->setStatus(err); return; }
      auto p = std::make_shared<Playing>();
      p->video = v;
      p->live = !strcmp(bt_video_field(v, "live"), "1") && *bt_video_field(v, "hls");
      if (!p->live) chooseFormats(v, self->m_caps, p->videoIndex, p->audioIndex);
      if (!p->live && p->videoIndex < 0) { self->setStatus(tr("No playable video format")); return; }
      self->play(p, start);
    }, Qt::QueuedConnection);
  }).detach();
}

void MpvItem::play(std::shared_ptr<Playing> p, double start) {
  reportStretch(false, true);
  m_report = Report();
  m_report.p = p;
  p->seq = ++m_seq;
  { std::lock_guard<std::mutex> lk(m_lock); m_current = p; }
  const QString title = QString::fromUtf8(bt_video_field(p->video, "title"));
  m_title = title; m_channel = QString::fromUtf8(bt_video_field(p->video, "author"));
  emit titleChanged();
  const bt_format* vf = p->live ? nullptr : bt_video_format(p->video, p->videoIndex);
  const bt_format* af = !p->live && p->audioIndex >= 0 ? bt_video_format(p->video, p->audioIndex) : nullptr;
  m_live = p->live;
  m_streamInfo = p->live ? QStringLiteral("HLS, up to %1p").arg(m_caps.maxHeight)
                         : QStringLiteral("%1 %2%3").arg(QString::fromUtf8(vf->quality), QString::fromUtf8(vf->codecs),
                                                         af ? QStringLiteral(" + ") + QString::fromUtf8(af->codecs) : QString());
  emit streamInfoChanged();
  if (af) qInfo("audio: itag %d %s %lld bps%s%s", af->itag, af->codecs, af->bitrate, af->audio_track ? ", track " : "", af->audio_track ? af->audio_track_name : "");
  const QByteArray base = "bt://" + QByteArray::number(p->seq);
  if (af) mpv_set_option_string(m_mpv, "audio-files", (base + "/a").constData());
  else { const char* clr[] = {"change-list", "audio-files", "clr", "", nullptr}; mpv_command(m_mpv, clr); }   // "" would be one empty file
  mpv_set_option_string(m_mpv, "start", start > 0 && !p->live ? QByteArray::number(start, 'f', 0).constData() : "none");
  const QByteArray url = base + (p->live ? "/live" : "/v");
  const char* cmd[] = {"loadfile", url.constData(), "replace", nullptr};
  mpv_command(m_mpv, cmd);
  mpv_set_property_string(m_mpv, "pause", "no");
  setStatus(tr("Loading"));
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
    info->cookie = new Cookie{p, s};
    info->read_fn = readFn; info->close_fn = closeFn; info->cancel_fn = cancelFn;
    return 0;
  }
  const int idx = u.endsWith("/a") ? p->audioIndex : p->videoIndex;
  const bt_format* f = bt_video_format(p->video, idx);
  if (!f) return MPV_ERROR_LOADING_FAILED;
  bt_stream* s = bt_stream_open(core(), p->video, f, 4 << 20);
  if (!s) return MPV_ERROR_LOADING_FAILED;
  info->cookie = new Cookie{p, s};
  info->read_fn = readFn; info->seek_fn = seekFn; info->size_fn = sizeFn; info->close_fn = closeFn; info->cancel_fn = cancelFn;
  return 0;
}

void MpvItem::stop() {
  ++m_resolving;   // a resolve still running is dropped when it ends
  setBusy(false);
  reportStretch(false, true);
  m_report = Report();
  const char* cmd[] = {"stop", nullptr};
  mpv_command(m_mpv, cmd);
  { std::lock_guard<std::mutex> lk(m_lock); m_current.reset(); }
  m_title.clear(); m_channel.clear(); emit titleChanged();
  m_streamInfo.clear(); m_live = false; emit streamInfoChanged();
  setStatus(QString());
}

QString MpvItem::videoId(const QString& linkOrId) const {
  QString id; double start = 0;
  return parseLink(linkOrId, id, start) ? id : QString();
}

bool MpvItem::isLink(const QString& text) const {
  QString id; double start = 0;
  const QString s = text.trimmed();
  return (s.contains(QLatin1String("youtube.com/")) || s.contains(QLatin1String("youtu.be/"))) && parseLink(s, id, start);
}

void MpvItem::setLoop(bool on) {
  if (on == m_loop) return;
  m_loop = on;
  mpv_set_property_string(m_mpv, "loop-file", on ? "inf" : "no");
  emit loopChanged();
}

void MpvItem::togglePause() {
  const char* cmd[] = {"cycle", "pause", nullptr};
  mpv_command_async(m_mpv, 0, cmd);
}

void MpvItem::seek(double seconds) {
  const QByteArray s = QByteArray::number(seconds, 'f', 3);
  const char* cmd[] = {"seek", s.constData(), "absolute", nullptr};
  mpv_command_async(m_mpv, 0, cmd);
}

void MpvItem::setVolume(double v) {
  mpv_set_property_async(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE, &v);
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
        if (!strcmp(pr->name, "time-pos")) { m_position = has ? *(double*)pr->data : 0; emit positionChanged(); if (has) reportProgress(); }
        else if (!strcmp(pr->name, "duration")) { m_duration = has ? *(double*)pr->data : 0; emit durationChanged(); }
        else if (!strcmp(pr->name, "pause")) { m_paused = has && *(int*)pr->data; emit pausedChanged(); if (m_paused) reportStretch(true, false); }
        else if (!strcmp(pr->name, "volume")) { if (has) { m_volume = *(double*)pr->data; emit volumeChanged(); } }
        else if (!strcmp(pr->name, "hwdec-current") && has) qInfo("decoder: %s", *(char**)pr->data);
        else if (!strcmp(pr->name, "eof-reached")) {
          const bool eof = has && *(int*)pr->data;
          if (eof && !m_eof && m_current) { reportStretch(false, true); emit ended(); }
          m_eof = eof;
        }
        break;
      }
      case MPV_EVENT_FILE_LOADED: setStatus(QString()); break;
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
