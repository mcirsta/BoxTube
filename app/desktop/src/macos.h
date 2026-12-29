// What the app asks of macOS itself: which video formats its hardware decodes, how bright a screen goes, and its system symbols as icons.
#pragma once
#include <QQuickImageProvider>

bool macDecodesVp9();
bool macDecodesAv1();
bool macDecodesVp9TenBit();              // (asked once)
double macHeadroom(class QWindow* w);    // how much brighter than white its screen can go: 1 for not at all (no window yet: the main screen)

// image://symbol/<code>/<pixels>/<aarrggbb>, for qml/Glyph.qml. The symbols come with the system and are not copied.
class SymbolProvider : public QQuickImageProvider {
 public:
  SymbolProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;
};
