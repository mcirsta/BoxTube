// The window without the system's title bar (Windows): the tab strip takes its place, as in a browser. The window
// keeps its frame, shadow and resize edges; the strip's empty part is the caption, so dragging, snapping and
// double-click to maximise stay the system's own. The strip draws the minimise, maximise and close buttons.
// Elsewhere `active` is false and the system's title bar stays.
#pragma once
#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

class WindowFrame : public QObject, public QAbstractNativeEventFilter {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool active READ active CONSTANT)
  // The caption, in the window's logical pixels: the strip's height, and its empty part from left to right.
  Q_PROPERTY(qreal captionHeight MEMBER m_height)
  Q_PROPERTY(qreal captionLeft MEMBER m_left)
  Q_PROPERTY(qreal captionRight MEMBER m_right)
 public:
  ~WindowFrame() override;
  bool active() const;
  Q_INVOKABLE void attach(QQuickWindow* window);
  // The window's content at this place and size. Qt's own arithmetic still counts the title bar that is gone.
  Q_INVOKABLE void place(int x, int y, int width, int height);
  bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override;

 private:
  QPointer<QQuickWindow> m_window;
  void* m_hwnd = nullptr;
  qreal m_height = 0, m_left = 0, m_right = 0;
};
