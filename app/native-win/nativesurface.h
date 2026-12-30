// The player's picture in a Qt Quick scene, as app/native-mac/nativesurface.h: its swap chain lies under Qt's own in the
// window (DirectComposition), kept where its item is, and the item draws a hole (hole()), so that anything above the item in
// the scene is drawn over the video. The window needs an alpha channel (QQuickWindow::setDefaultAlphaBuffer) and
// Direct3D 11. It reaches into three fields of Qt's private classes: look at nativesurface.cpp with each new Qt.
#pragma once
#include <QPointer>
#include <QQuickItem>
#include <memory>

class NativePlayer;

class NativeSurface : public QObject {
 public:
  NativeSurface(QQuickItem* item, NativePlayer* player);   // the player outlives this
  ~NativeSurface() override;
  static QSGNode* hole(QSGNode* old, const QRectF& rect);  // for the item's updatePaintNode
  struct Layer;
 private:
  void enter(QQuickWindow* w);
  QQuickItem* m_item; std::shared_ptr<Layer> m_layer; QPointer<QObject> m_host;
};
