// What the app asks of macOS itself: which video formats its hardware decodes, whether a screen shows HDR, and its system symbols as icons.
#pragma once
#include <QQuickImageProvider>

bool macDecodesVp9();
bool macDecodesAv1();
bool macDecodesHdr();                 // 10-bit VP9 (asked once)
bool macShowsHdr(class QWindow* w);   // its screen can go brighter than white (no window yet: the main screen)

// image://symbol/<code>/<pixels>/<aarrggbb>, for qml/Glyph.qml. The symbols come with the system and are not copied.
class SymbolProvider : public QQuickImageProvider {
 public:
  SymbolProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;
};
