#include "symbols_linux.h"
#include <QColor>
#include <QFile>
#include <QPainter>
#include <QStringList>
#include <QSvgRenderer>

QImage SymbolProvider::requestImage(const QString& id, QSize* size, const QSize&) {
  const QStringList parts = id.split('/');
  const int side = parts.size() == 3 ? qBound(1, parts[1].toInt(), 1024) : 1;
  QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
  out.fill(Qt::transparent);
  if (size) *size = out.size();
  if (parts.size() != 3) return out;
  QFile f(QStringLiteral(":/symbols/%1.svg").arg(parts[0]));
  if (!f.open(QIODevice::ReadOnly)) { qWarning("no symbol for icon %s", qPrintable(parts[0])); return out; }
  const QColor c = QColor::fromRgba(parts[2].toUInt(nullptr, 16));
  QSvgRenderer svg(f.readAll().replace("currentColor", c.name().toLatin1()));
  QPainter p(&out);
  p.setOpacity(c.alphaF());
  svg.render(&p);
  return out;
}
