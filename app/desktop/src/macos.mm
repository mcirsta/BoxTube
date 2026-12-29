#include "macos.h"
#import <AppKit/AppKit.h>
#import <VideoToolbox/VideoToolbox.h>
#include <QHash>
#include <QStringList>
#include <QWindow>
#include "videodecoder.h"

bool macDecodesVp9() {
  VTRegisterSupplementalVideoDecoderIfAvailable(kCMVideoCodecType_VP9);
  return VTIsHardwareDecodeSupported(kCMVideoCodecType_VP9);
}
bool macDecodesVp9TenBit() { static const bool yes = nativeDecodesHdr(); return yes; }
double macHeadroom(QWindow* w) {
  NSScreen* s = w && w->handle() ? ((__bridge NSView*)(void*)w->winId()).window.screen : nil;
  return (s ? s : NSScreen.mainScreen).maximumPotentialExtendedDynamicRangeColorComponentValue;
}
bool macDecodesAv1() { return VTIsHardwareDecodeSupported(kCMVideoCodecType_AV1); }

// The app's icons are named by their characters in Windows' icon font (qml/Glyph.qml); here their system symbols.
static NSString* symbolFor(const QString& code) {
  static const QHash<QString, const char*> names = {
    {"e700", "line.3.horizontal"}, {"e706", "sun.max"}, {"e708", "moon"}, {"e70d", "chevron.down"}, {"e70e", "chevron.up"},
    {"e710", "plus"}, {"e711", "xmark"}, {"e713", "gearshape"}, {"e9d9", "doc.text"}, {"e714", "video"}, {"e721", "magnifyingglass"},
    {"e72b", "arrow.left"}, {"e72d", "square.and.arrow.up"}, {"e73e", "checkmark"}, {"e73f", "arrow.down.right.and.arrow.up.left"},
    {"e740", "arrow.up.left.and.arrow.down.right"}, {"e74f", "speaker.slash"}, {"e768", "play.fill"}, {"e769", "pause.fill"},
    {"e76c", "chevron.right"}, {"e774", "globe"}, {"e77b", "person"}, {"e790", "paintpalette"}, {"e7e8", "power"},
    {"e7f4", "display"}, {"e7f6", "headphones"}, {"e80f", "house"}, {"e81c", "clock.arrow.circlepath"}, {"e823", "clock"},
    {"e893", "forward.end"}, {"e896", "arrow.down.to.line"}, {"e8a7", "arrow.up.right.square"}, {"e8bb", "xmark"},
    {"e8d7", "key"}, {"e8e1", "hand.thumbsup"}, {"e8fd", "list.bullet"}, {"e921", "minus"}, {"e922", "square"},
    {"e923", "square.on.square"}, {"e93e", "dot.radiowaves.left.and.right"}, {"e993", "speaker.wave.1"},
    {"e994", "speaker.wave.2"}, {"e995", "speaker.wave.3"}};
  const char* n = names.value(code, nullptr);
  if (!n) qWarning("no system symbol for icon %s", qPrintable(code));
  return [NSString stringWithUTF8String:n ? n : "questionmark"];
}

SymbolProvider::SymbolProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

// id: <character code>/<side in device pixels>/<colour as aarrggbb>
QImage SymbolProvider::requestImage(const QString& id, QSize* size, const QSize&) {
  const QStringList parts = id.split('/');
  const int side = parts.size() == 3 ? qBound(1, parts[1].toInt(), 1024) : 1;
  QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
  out.fill(Qt::transparent);
  if (size) *size = out.size();
  if (parts.size() != 3) return out;
  const QColor c = QColor::fromRgba(parts[2].toUInt(nullptr, 16));
  @autoreleasepool {
    NSImage* symbol = [NSImage imageWithSystemSymbolName:symbolFor(parts[0]) accessibilityDescription:nil];
    symbol = [symbol imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:side * 0.8 weight:NSFontWeightRegular]];
    if (!symbol) return out;
    const NSSize s = symbol.size;
    const CGFloat k = MIN(1.0, side / MAX(s.width, s.height));
    const NSRect at = NSMakeRect((side - s.width * k) / 2, (side - s.height * k) / 2, s.width * k, s.height * k);
    CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef cg = CGBitmapContextCreate(out.bits(), side, side, 8, out.bytesPerLine(), rgb, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
    CGColorSpaceRelease(rgb);
    if (!cg) return out;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:NO];
    [symbol drawInRect:at fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1];
    [[NSColor colorWithSRGBRed:c.redF() green:c.greenF() blue:c.blueF() alpha:c.alphaF()] set];
    NSRectFillUsingOperation(NSMakeRect(0, 0, side, side), NSCompositingOperationSourceIn);   // the symbol's shape in the colour
    [NSGraphicsContext restoreGraphicsState];
    CGContextRelease(cg);
  }
  return out;
}
