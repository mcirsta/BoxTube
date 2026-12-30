// The player's picture in a Qt Quick scene, as app/native-win/nativesurface.h: its surface lies under Qt's own in the window
// (a wl_subsurface), kept where its item is, and the item draws a hole (hole()), so that anything above the item in the scene
// is drawn over the video. Where nothing is and the video fills the window, it lies on top instead: the compositor can then
// give it to the screen as it is. The window needs an alpha channel (QQuickWindow::setDefaultAlphaBuffer).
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
