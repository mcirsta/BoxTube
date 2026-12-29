// The prototype's player as a QML item: NativePlayer shown through NativeSurface.
#pragma once
#include <QQuickItem>
#include <QTimer>
#include "nativeplayer.h"
#include "nativesurface.h"

class NativeVideoItem : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(double position READ position NOTIFY tick)
  Q_PROPERTY(double duration READ duration NOTIFY tick)
  Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY changed)
  Q_PROPERTY(bool waiting READ waiting NOTIFY changed)
  Q_PROPERTY(bool ended READ ended NOTIFY changed)
  Q_PROPERTY(double rate READ rate WRITE setRate NOTIFY changed)
  Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY changed)
  Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY changed)
  Q_PROPERTY(QString details READ details NOTIFY tick)
 public:
  explicit NativeVideoItem(QQuickItem* parent = nullptr);
  ~NativeVideoItem() override;
  NativePlayer& player() { return m_player; }
  void openWith(std::unique_ptr<ByteSource> video, std::unique_ptr<ByteSource> audio, const QString& title);
  void setStatus(const QString& s) { m_status = s; emit changed(); }
  double position() const { return m_player.position(); }
  double duration() const { return m_player.duration(); }
  bool paused() const { return m_player.paused(); }
  bool waiting() const { return m_player.waiting(); }
  bool ended() const { return m_player.ended(); }
  double rate() const { return m_rate; }
  double volume() const { return m_volume; }
  bool muted() const { return m_muted; }
  QString status() const;
  QString title() const { return m_title; }
  QString details() const { return m_details; }
  void setPaused(bool on) { m_player.setPaused(on); emit changed(); }
  void setRate(double r) { m_rate = r; m_player.setRate(r); emit changed(); }
  void setVolume(double v) { m_volume = v; m_player.setVolume(m_volume, m_muted); emit changed(); }
  void setMuted(bool m) { m_muted = m; m_player.setVolume(m_volume, m_muted); emit changed(); }
  Q_INVOKABLE void seek(double t) { m_player.seek(t); emit tick(); }
 signals:
  void tick();
  void changed();
 protected:
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
 private:
  NativePlayer m_player;
  QTimer m_timer;
  std::unique_ptr<NativeSurface> m_surface;   // after m_player: its layer outlives it
  double m_rate = 1, m_volume = 1; bool m_muted = false;
  QString m_status, m_title, m_details;
};
