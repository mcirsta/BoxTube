// PlayerItem on libmpv: Windows and Linux (macOS: playeritem_mac.cpp). mpv draws into a texture on the window's graphics
// device (videorenderer.h) and reads the media through the core, as "bt://" streams.
#include "playeritem.h"
#include "playing.h"
#include "videorenderer.h"
#include <QMetaObject>
#include <QPointer>
#include <QQuickWindow>
#include <QRunnable>
#include <QSGSimpleTextureNode>
#include <algorithm>
#include <cstring>
#include <mpv/client.h>
#include <mpv/stream_cb.h>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <objbase.h>
#endif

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

struct PlayerItem::Backend {
  std::shared_ptr<MpvCore> core;
  mpv_handle* mpv = nullptr;          // core->handle
  QPointer<VideoRenderer> renderer;   // render thread
  bool noRenderer = false;
  static int openStream(void* user, char* uri, mpv_stream_cb_info* info);
  static void onWakeup(void* item) { auto* i = (PlayerItem*)item; QMetaObject::invokeMethod(i, [i] { i->playerEvents(); }, Qt::QueuedConnection); }   // any thread
};

namespace {
// ---- stream protocol: bt://<seq>/v and bt://<seq>/a read through the core's read-ahead stream
struct Cookie { std::shared_ptr<Playing> playing; bt_stream* stream; std::shared_ptr<NetStats> net; };   // net: video streams
int64_t readFn(void* c, char* buf, uint64_t n) {
  const long long r = bt_stream_read(((Cookie*)c)->stream, buf, (long long)n);
  if (r < 0) qWarning("media read failed: %s", bt_last_error(PlayerItem::core()));
  return r;
}
int64_t seekFn(void* c, int64_t pos) { const long long r = bt_stream_seek(((Cookie*)c)->stream, pos); return r < 0 ? MPV_ERROR_GENERIC : r; }
int64_t sizeFn(void* c) { return bt_stream_size(((Cookie*)c)->stream); }
void cancelFn(void* c) { qInfo("media stream cancelled"); bt_stream_cancel(((Cookie*)c)->stream); }
void closeFn(void* c) { Cookie* k = (Cookie*)c; if (k->net) k->net->remove(k->stream); bt_stream_close(k->stream); delete k; }

}  // namespace

// Everything sent to mpv from the GUI thread is asynchronous: the synchronous calls wait while mpv opens a video.
static void setString(mpv_handle* h, const char* name, const char* value) { mpv_set_property_async(h, 0, name, MPV_FORMAT_STRING, &value); }

PlayerItem::PlayerItem(QQuickItem* parent) : QQuickItem(parent), m_b(std::make_unique<Backend>()) {
  init();
  m_b->core = std::make_shared<MpvCore>();
  m_b->core->handle = m_b->mpv = mpv_create();
  if (!m_b->mpv) qFatal("libmpv: mpv_create failed");
  const char* opts[][2] = {{"vo", "libmpv"}, {"hwdec", "auto-safe"}, {"terminal", "no"}, {"input-default-bindings", "no"},
                           {"input-vo-keyboard", "no"}, {"cache", "yes"}, {"demuxer-max-bytes", "64MiB"}, {"demuxer-max-back-bytes", "16MiB"},
                           {"keep-open", "yes"}, {"idle", "yes"}, {"audio-client-name", "BoxTube"}};
  for (auto& o : opts) mpv_set_option_string(m_b->mpv, o[0], o[1]);
  if (mpv_initialize(m_b->mpv) < 0) qFatal("libmpv: mpv_initialize failed");
  mpv_stream_cb_add_ro(m_b->mpv, "bt", this, &Backend::openStream);
  mpv_request_log_messages(m_b->mpv, "warn");
  mpv_observe_property(m_b->mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
  mpv_observe_property(m_b->mpv, 0, "duration", MPV_FORMAT_DOUBLE);
  mpv_observe_property(m_b->mpv, 0, "pause", MPV_FORMAT_FLAG);
  mpv_observe_property(m_b->mpv, 0, "volume", MPV_FORMAT_DOUBLE);
  mpv_observe_property(m_b->mpv, 0, "mute", MPV_FORMAT_FLAG);
  mpv_observe_property(m_b->mpv, 0, "hwdec-current", MPV_FORMAT_STRING);
  mpv_observe_property(m_b->mpv, 0, "eof-reached", MPV_FORMAT_FLAG);   // keep-open: the end pauses here instead of ending the file
  mpv_observe_property(m_b->mpv, 0, "paused-for-cache", MPV_FORMAT_FLAG);
  mpv_observe_property(m_b->mpv, 0, "demuxer-cache-duration", MPV_FORMAT_DOUBLE);
  mpv_observe_property(m_b->mpv, 0, "frame-drop-count", MPV_FORMAT_INT64);
  mpv_observe_property(m_b->mpv, 0, "decoder-frame-drop-count", MPV_FORMAT_INT64);
  if (qEnvironmentVariableIsSet("BOXTUBE_ABR_LOG")) {
    mpv_observe_property(m_b->mpv, 0, "vo-delayed-frame-count", MPV_FORMAT_INT64);
    mpv_observe_property(m_b->mpv, 0, "mistimed-frame-count", MPV_FORMAT_INT64);
  }
  mpv_set_wakeup_callback(m_b->mpv, &Backend::onWakeup, this);
}

PlayerItem::~PlayerItem() {
  if (m_b->mpv) mpv_set_wakeup_callback(m_b->mpv, nullptr, nullptr);
  // the player itself goes when the render context, if any, has been freed on the render thread
}

QSGNode* PlayerItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
  const QSize px = (size() * window()->effectiveDevicePixelRatio()).toSize();
  if (!m_b->renderer && !m_b->noRenderer) {
    m_b->renderer = VideoRenderer::create(window(), m_b->core);
    if (!m_b->renderer) {
      m_b->noRenderer = true;
      QMetaObject::invokeMethod(this, [this] { setStatus(tr("Video output is not available with this graphics API")); }, Qt::QueuedConnection);
    }
  }
  if (!m_b->renderer || px.isEmpty()) { delete old; return nullptr; }
  auto* node = static_cast<QSGSimpleTextureNode*>(old);
  if (!node) { node = new QSGSimpleTextureNode; node->setFiltering(QSGTexture::Linear); }
  m_b->renderer->updateNode(node, px);
  node->setRect(boundingRect());
  return node;
}

void PlayerItem::releaseResources() {
  // Leaving the window: free the render context on the render thread.
  struct Drop : QRunnable { QPointer<VideoRenderer> r; void run() override { delete r.data(); } };
  if (m_b->renderer && window()) { auto* job = new Drop; job->r = m_b->renderer; window()->scheduleRenderJob(job, QQuickWindow::NoStage); }
  m_b->renderer = nullptr;
  m_b->noRenderer = false;
}

void PlayerItem::applyMute() {   // the person's mute, or a SponsorBlock mute stretch
  int f = m_muted || m_sponsorMuted ? 1 : 0;
  mpv_set_property_async(m_b->mpv, 0, "mute", MPV_FORMAT_FLAG, &f);
}

void PlayerItem::openStreams(std::shared_ptr<Playing> p, double start, bool same) {
  const bool sound = !p->live && p->audioIndex >= 0;
  const QByteArray base = "bt://" + QByteArray::number(p->seq);
  if (sound && !p->audioOnly) {   // as a list: a string would be split at the system's path separator, on Linux the : of bt://
    QByteArray file = base + "/a";
    mpv_node item{}, list{}; mpv_node_list items{1, &item, nullptr};
    item.format = MPV_FORMAT_STRING; item.u.string = file.data();
    list.format = MPV_FORMAT_NODE_ARRAY; list.u.list = &items;
    mpv_set_property(m_b->mpv, "audio-files", MPV_FORMAT_NODE, &list);
  }
  else { const char* clr[] = {"change-list", "audio-files", "clr", "", nullptr}; mpv_command_async(m_b->mpv, 0, clr); }   // "" would be one empty file
  // Over SABR, read ahead 60 s at most: one answer carries both tracks, and mpv would otherwise read the small audio
  // file far ahead of the video (64 MB of it), each request for it bringing video the feed does not keep.
  static const QByteArray cacheSecs = [this] { char* s = mpv_get_property_string(m_b->mpv, "cache-secs"); const QByteArray r = s ? s : "3600"; mpv_free(s); return r; }();
  mpv_set_option_string(m_b->mpv, "cache-secs", p->sabr ? "60" : cacheSecs.constData());
  mpv_set_option_string(m_b->mpv, "start", start > 0 && !p->live ? QByteArray::number(start, 'f', 3).constData() : "none");
  const QByteArray url = base + (p->live ? "/live" : p->audioOnly ? "/a" : "/v");
  const char* cmd[] = {"loadfile", url.constData(), "replace", nullptr};
  mpv_command_async(m_b->mpv, 0, cmd);
  if (!same) { setString(m_b->mpv, "pause", m_openPaused ? "yes" : "no"); m_openPaused = false; }
  setStatus(tr("Loading"));
}

void PlayerItem::stopStreams() { const char* cmd[] = {"stop", nullptr}; mpv_command_async(m_b->mpv, 0, cmd); }

void PlayerItem::measure() {}   // mpv reports as it plays (events)

bool PlayerItem::hdrPossible() const { return false; }   // the picture goes through an 8-bit texture
double PlayerItem::screenHeadroom() const { return 1; }

void PlayerItem::removeSubtitle() {
  setString(m_b->mpv, "sid", "no");
  const char* clr[] = {"sub-remove", nullptr};
  mpv_command_async(m_b->mpv, 0, clr);
}

void PlayerItem::addSubtitle() {
  if (m_subText.isEmpty()) return;
  const QByteArray src = "memory://" + m_subText;
  const char* cmd[] = {"sub-add", src.constData(), "select", nullptr};
  mpv_command_async(m_b->mpv, 0, cmd);
}

void PlayerItem::setSubtitleLift(double f) {
  if (f == m_subLift) return;
  m_subLift = f;
  // sub-margin-y counts in a 720-line frame; mpv keeps its own 22 at the bottom
  const QByteArray m = QByteArray::number(22 + int(f * 720));
  setString(m_b->mpv, "sub-margin-y", m.constData());
  emit speedChanged();
}

void PlayerItem::setSpeed(double s) {
  if (s < 0.25 || s > 2 || s == m_speed) return;
  m_speed = s;
  emit speedChanged();
  mpv_set_property_async(m_b->mpv, 0, "speed", MPV_FORMAT_DOUBLE, &s);
}

int PlayerItem::Backend::openStream(void* user, char* uri, mpv_stream_cb_info* info) {
  PlayerItem* self = (PlayerItem*)user;
  const QByteArray u(uri);   // bt://<seq>/v or /a
  const int slash = u.lastIndexOf('/');
  const int seq = u.mid(5, slash - 5).toInt();
  std::shared_ptr<Playing> p;
  { std::lock_guard<std::mutex> lk(self->m_lock); p = self->m_current; }
  if (!p || p->seq != seq) return MPV_ERROR_LOADING_FAILED;
  if (u.endsWith("/live")) {   // endless and not seekable: no seek or size callbacks
    bt_stream* s = bt_live_open(PlayerItem::core(), p->video, self->m_caps.maxHeight);
    if (!s) return MPV_ERROR_LOADING_FAILED;
    info->cookie = new Cookie{p, s, nullptr};
    info->read_fn = readFn; info->close_fn = closeFn; info->cancel_fn = cancelFn;
    return 0;
  }
  const bool video = !u.endsWith("/a");
  const bt_format* f = bt_video_format(p->video, video ? p->videoIndex : p->audioIndex);
  if (!f) return MPV_ERROR_LOADING_FAILED;
  bt_stream* s = p->sabr ? bt_sabr_stream_open(PlayerItem::core(), p->video, bt_video_format(p->video, p->videoIndex), bt_video_format(p->video, p->audioIndex), video ? 0 : 1, 4 << 20)
                         : bt_stream_open(PlayerItem::core(), p->video, f, 4 << 20);
  if (!s) { qWarning("media stream: %s", bt_last_error(PlayerItem::core())); return MPV_ERROR_LOADING_FAILED; }
  if (video) self->m_net->add(s);
  info->cookie = new Cookie{p, s, video ? self->m_net : nullptr};
  info->read_fn = readFn; info->seek_fn = seekFn; info->size_fn = sizeFn; info->close_fn = closeFn; info->cancel_fn = cancelFn;
  return 0;
}

void PlayerItem::setLoop(bool on) {
  if (on == m_loop) return;
  m_loop = on;
  emit loopChanged();
  setString(m_b->mpv, "loop-file", on ? "inf" : "no");
}

void PlayerItem::togglePause() {
  const char* cmd[] = {"cycle", "pause", nullptr};
  mpv_command_async(m_b->mpv, 0, cmd);
}

void PlayerItem::seekTo(double seconds) {
  const QByteArray s = QByteArray::number(seconds, 'f', 3);
  const char* cmd[] = {"seek", s.constData(), "absolute", nullptr};
  mpv_command_async(m_b->mpv, 0, cmd);
}

void PlayerItem::setVolume(double v) {
  v = std::clamp(v, 0.0, 100.0);
  mpv_set_property_async(m_b->mpv, 0, "volume", MPV_FORMAT_DOUBLE, &v);
}

void PlayerItem::frameStep(int direction) {
  const char* cmd[] = {direction < 0 ? "frame-back-step" : "frame-step", nullptr};
  mpv_command_async(m_b->mpv, 0, cmd);
}

void PlayerItem::playerEvents() {
  for (;;) {
    mpv_event* ev = mpv_wait_event(m_b->mpv, 0);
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
