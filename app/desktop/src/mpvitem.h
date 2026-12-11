// Video surface + player: resolves a video with the core, picks formats, plays them in libmpv (render API into a
// texture on the window's graphics device, see VideoRenderer; media bytes come from the core through "bt://").
#pragma once
#include <QPointer>
#include <QQuickItem>
#include <QString>
#include <memory>
#include <mutex>
#include <qqmlintegration.h>
#include "boxtube.h"
#include "formats.h"

struct mpv_handle;
class VideoRenderer;
// The player handle; shared with the render context, which must be freed first.
struct MpvCore {
  mpv_handle* handle = nullptr;
  ~MpvCore();
};
struct Playing;   // one resolved video and its chosen formats; shared with the open streams

class MpvItem : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QString title READ title NOTIFY titleChanged)
  Q_PROPERTY(QString channel READ channel NOTIFY titleChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
  Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
  Q_PROPERTY(double position READ position NOTIFY positionChanged)
  Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
  Q_PROPERTY(QString streamInfo READ streamInfo NOTIFY streamInfoChanged)
  Q_PROPERTY(bool live READ live NOTIFY streamInfoChanged)   // a live broadcast: no seeking, no duration
  Q_PROPERTY(bool loop READ loop WRITE setLoop NOTIFY loopChanged)   // play the video again at its end (Shorts)
 public:
  explicit MpvItem(QQuickItem* parent = nullptr);
  ~MpvItem() override;

  QString title() const { return m_title; }
  QString channel() const { return m_channel; }
  QString status() const { return m_status; }
  bool busy() const { return m_busy; }
  bool paused() const { return m_paused; }
  double duration() const { return m_duration; }
  double position() const { return m_position; }
  double volume() const { return m_volume; }
  QString streamInfo() const { return m_streamInfo; }
  bool live() const { return m_live; }
  bool loop() const { return m_loop; }
  void setLoop(bool on);
  void setVolume(double v);

  Q_INVOKABLE void open(const QString& linkOrId);
  Q_INVOKABLE void togglePause();
  Q_INVOKABLE void seek(double seconds);
  Q_INVOKABLE void stop();
  // A YouTube address with a video in it (watch?v=, youtu.be/, /shorts/, /embed/, /live/); a bare id is not one.
  Q_INVOKABLE bool isLink(const QString& text) const;
  Q_INVOKABLE QString videoId(const QString& linkOrId) const;   // "" if none

  static bt_core* core();

 signals:
  void titleChanged(); void statusChanged(); void busyChanged(); void pausedChanged();
  void durationChanged(); void positionChanged(); void volumeChanged(); void streamInfoChanged();
  void loopChanged();
  void ended();   // the video played to its end (not when looping)

 private slots:
  void onMpvEvents();

 private:
  void setStatus(const QString& s) { if (s != m_status) { m_status = s; emit statusChanged(); } }
  void setBusy(bool b) { if (b != m_busy) { m_busy = b; emit busyChanged(); } }
  void play(std::shared_ptr<Playing> p, double start);
  // Viewing reports (bt_report_*), as YouTube's player sends them: they shape the home page.
  void reportProgress();
  void reportStretch(bool paused, bool final);
  static int openStream(void* user, char* uri, struct mpv_stream_cb_info* info);
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
  void releaseResources() override;

  std::shared_ptr<MpvCore> m_core;
  mpv_handle* m_mpv = nullptr;          // m_core->handle
  QPointer<VideoRenderer> m_renderer;   // render thread
  bool m_noRenderer = false;
  std::mutex m_lock;                    // m_current: read from mpv's stream threads
  std::shared_ptr<Playing> m_current;
  int m_seq = 0, m_resolving = 0;
  DecodeCaps m_caps;
  QString m_title, m_channel, m_status, m_streamInfo;
  bool m_live = false, m_loop = false, m_eof = false;
  bool m_busy = false, m_paused = false;
  double m_duration = 0, m_position = 0, m_volume = 100;
  struct Report { std::shared_ptr<Playing> p; bool started = false; double from = 0, last = 0; qint64 sentMs = 0; } m_report;
};
