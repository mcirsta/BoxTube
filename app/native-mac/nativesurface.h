// The native picture in a Qt Quick scene. Apple's layer lies in Qt's own view, under the layer Qt draws in; this keeps it
// where its item is, and the item draws a hole (hole()), so that anything above the item in the scene (the controls) is drawn
// over the video. The window needs an alpha channel (QQuickWindow::setDefaultAlphaBuffer) and Metal; what is behind the
// item, the window's colour included, may be opaque.
#pragma once
#include <QObject>
#include <QQuickItem>

class NativeSurface : public QObject {
 public:
  NativeSurface(QQuickItem* item, void* layer);   // layer: a CALayer, which outlives this
  ~NativeSurface() override;
  static QSGNode* hole(QSGNode* old, const QRectF& rect);   // for the item's updatePaintNode
  bool seen() const;   // the window can be seen: not covered, hidden, or on a display that is off
 private:
  void enter(QQuickWindow* w);
  void place();
  QQuickItem* m_item; void* m_layer; QMetaObject::Connection m_frames;
};
