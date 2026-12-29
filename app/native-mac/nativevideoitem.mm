#include "nativevideoitem.h"

NativeVideoItem::NativeVideoItem(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents);
  m_surface = std::make_unique<NativeSurface>(this, m_player.layer());
  m_player.changed = [this] { emit changed(); };
  connect(&m_timer, &QTimer::timeout, this, [this] {
    const auto s = m_player.stats();
    m_details = QString("%1x%2 %3 | decoded %4, shown %5, dropped %6 of %7 | hidden frames kept %8, shown again %9 | to software %10, failed %11, stalls %12 | ahead %13 s video, %14 s sound, %15 s read | sound gaps %16 | shown late by %17 ms in all")
      .arg(s.width).arg(s.height).arg(QString(s.codec) + (s.hardware ? " in hardware" : " in software")).arg(s.decoded).arg(s.shown).arg(s.displayDropped).arg(s.displayTotal).arg(s.keptHidden).arg(s.reshown).arg(s.switches)
      .arg(s.failed).arg(s.stalls).arg(s.videoAhead, 0, 'f', 1).arg(s.audioAhead, 0, 'f', 1).arg(s.buffered, 0, 'f', 0).arg(s.soundGaps).arg(s.displayDelay * 1000, 0, 'f', 0);
    emit tick();
  });
  m_timer.start(250);
}
NativeVideoItem::~NativeVideoItem() = default;

QString NativeVideoItem::status() const { const QString e = QString::fromStdString(m_player.error()); return e.isEmpty() ? m_status : e; }

void NativeVideoItem::openWith(std::unique_ptr<ByteSource> v, std::unique_ptr<ByteSource> a, const QString& title) {
  m_title = title; m_status.clear();
  m_player.open(std::move(v), std::move(a));
  m_player.setRate(m_rate); m_player.setVolume(m_volume, m_muted);
  emit changed();
}

QSGNode* NativeVideoItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) { return NativeSurface::hole(old, boundingRect()); }
