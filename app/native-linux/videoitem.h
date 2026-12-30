#pragma once
#include <QQuickItem>
#include <QTimer>
#include "nativeplayer.h"
#include "nativesurface.h"

class VideoItem : public QQuickItem {   // the test window's
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QString line READ line NOTIFY lineChanged)
 public:
  VideoItem() : m_surface(this, &player) {
    setFlag(ItemHasContents);
    connect(&m_t, &QTimer::timeout, this, &VideoItem::lineChanged); m_t.start(500);
    player.changed = [this] { QMetaObject::invokeMethod(this, [this] { update(); emit lineChanged(); }, Qt::QueuedConnection); };
  }
  NativePlayer player;
  QString line() const {
    const auto s = player.stats();
    return QString::asprintf("%.1f / %.1f s%s  %dx%d %s%s %s  shown %d, late %d, stalls %d, failed %d  upload %.1f ms, ready %d  sound %s ahead %.1f s, off %.1f ms (worst %.1f, set %d) %s", player.position(), player.duration(), player.waiting() ? " (waiting)" : player.ended() ? " (ended)" : player.paused() ? " (paused)" : "",
      s.width, s.height, s.codec, s.glows ? " HDR" : s.hdr ? " HDR, fitted" : "", s.hardware ? "on the card" : "in software", s.shown, s.late, s.stalls, s.failed, s.bringMs, s.queued, s.sound ? "on" : "none", s.soundAhead, s.syncMs, s.syncWorst, s.corrected, player.error().c_str());
  }
  Q_INVOKABLE void toggle() { player.setPaused(!player.paused()); }
  Q_INVOKABLE void skip(double s) { player.seek(player.position() + s); }
 signals:
  void lineChanged();
 protected:
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override { return NativeSurface::hole(old, boundingRect()); }
 private:
  NativeSurface m_surface; QTimer m_t;
};
