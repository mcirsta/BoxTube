// The app's icons on Linux: image://symbol/<code>/<pixels>/<aarrggbb>, for qml/Glyph.qml, as macos.h has it for macOS. They are
// named by their characters in Windows' icon font and drawn from app/icons/symbols (Lucide, whose licence is beside them).
#pragma once
#include <QQuickImageProvider>

class SymbolProvider : public QQuickImageProvider {
 public:
  SymbolProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
  QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;
};
