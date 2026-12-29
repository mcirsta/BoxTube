#include "nativesurface.h"
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>

NativeSurface::NativeSurface(QQuickItem* item, void* layer) : m_item(item), m_layer(layer) {
  connect(item, &QQuickItem::windowChanged, this, &NativeSurface::enter);
  enter(item->window());
}
NativeSurface::~NativeSurface() { [(__bridge CALayer*)m_layer removeFromSuperlayer]; }

void NativeSurface::enter(QQuickWindow* w) {
  disconnect(m_frames);
  if (w) m_frames = connect(w, &QQuickWindow::afterAnimating, this, &NativeSurface::place);   // before each frame Qt draws
  else [(__bridge CALayer*)m_layer removeFromSuperlayer];
}

bool NativeSurface::seen() const {
  QQuickWindow* w = m_item->window();
  if (!w || !w->handle() || !m_item->isVisible()) return false;
  return ((__bridge NSView*)(void*)w->winId()).window.occlusionState & NSWindowOcclusionStateVisible;
}

void NativeSurface::place() {
  QQuickWindow* w = m_item->window();
  if (!w || !w->handle()) return;
  NSView* qt = (__bridge NSView*)(void*)w->winId();
  CALayer* v = (__bridge CALayer*)m_layer;
  CALayer* host = qt.layer;
  if (!host) return;
  static const bool log = qEnvironmentVariableIsSet("BT_LAYERS");
  [CATransaction begin]; [CATransaction setDisableActions:YES];
  if (v.superlayer != host) {
    if (log) NSLog(@"Qt's layer: %@, flipped %d; in it: %@", host, host.geometryFlipped, host.sublayers);
    // Qt's view has a layer of its own with the one it draws in inside (Qt 6.9 and later): the video goes under that.
    if ([host isKindOfClass:CAMetalLayer.class]) { qWarning("the video cannot be put under Qt's picture"); [CATransaction commit]; disconnect(m_frames); return; }
    [host insertSublayer:v atIndex:0];
    v.zPosition = -1;
  }
  const QRectF r = m_item->mapRectToScene(m_item->boundingRect());
  const CGRect at = [qt convertRectToLayer:NSMakeRect(r.x(), qt.flipped ? r.y() : qt.bounds.size.height - r.bottom(), r.width(), r.height())];
  if (!CGRectEqualToRect(at, v.frame)) v.frame = at;
  if (v.hidden == m_item->isVisible()) v.hidden = !m_item->isVisible();
  [CATransaction commit];
}

QSGNode* NativeSurface::hole(QSGNode* old, const QRectF& rect) {
  auto* n = static_cast<QSGGeometryNode*>(old);
  if (!n) {
    n = new QSGGeometryNode;
    auto* g = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 4);
    g->setDrawingMode(QSGGeometry::DrawTriangleStrip);
    n->setGeometry(g); n->setFlag(QSGNode::OwnsGeometry);
    auto* m = new QSGFlatColorMaterial; m->setColor(QColor(0, 0, 0, 0)); m->setFlag(QSGMaterial::Blending, false);   // replaces what is there: the hole
    n->setMaterial(m); n->setFlag(QSGNode::OwnsMaterial);
  }
  QSGGeometry::updateRectGeometry(n->geometry(), rect);
  n->markDirty(QSGNode::DirtyGeometry);
  return n;
}
