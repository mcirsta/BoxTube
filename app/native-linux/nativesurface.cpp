#include "nativesurface.h"
#include "nativeplayer.h"
#include "wayland.h"
#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>
#include <qpa/qplatformwindow_p.h>

struct NativeSurface::Layer { QQuickItem* item; NativePlayer* player; };   // the GUI's thread; Qt's drawing thread while that waits

namespace {
bool draws(const QQuickItem* i) {
  if (!i->isVisible() || i->opacity() <= 0) return false;
  if (i->flags() & QQuickItem::ItemHasContents && i->width() > 0 && i->height() > 0) return true;
  for (const QQuickItem* c : i->childItems()) if (draws(c)) return true;
  return false;
}
// Something is drawn over the item: in it, or after it or one it is in. Where nothing is and the video fills the window, Qt's
// picture is left out, and with it the work of putting the two together.
bool covered(const QQuickItem* i) {
  for (const QQuickItem* c : i->childItems()) if (draws(c)) return true;
  for (const QQuickItem* p = i->parentItem(); p; i = p, p = p->parentItem()) {
    bool after = false;
    for (const QQuickItem* c : p->childItems()) {
      if (c == i) { after = true; continue; }
      if ((c->z() > i->z() || (c->z() == i->z() && after)) && draws(c)) return true;
    }
  }
  return false;
}

// The layers of one window: black at the bottom (so that the desktop never shows through a hole), the videos, Qt's own.
// Places and order change with Qt's next picture (they are the parent's to commit), so that they always fit it.
class Host : public QObject {
 public:
  using LayerPtr = std::shared_ptr<NativeSurface::Layer>;
  static Host* of(QQuickWindow* w) {
    for (QObject* c : w->children()) if (auto* h = dynamic_cast<Host*>(c)) return h;
    return new Host(w);
  }
  ~Host() override { clear(); }
  std::vector<LayerPtr> layers;

 private:
  explicit Host(QQuickWindow* w) : QObject(w), m_w(w) {
    connect(w, &QQuickWindow::afterSynchronizing, this, &Host::look, Qt::DirectConnection);   // before Qt's picture is handed over; the GUI's thread waits
    connect(w, &QQuickWindow::frameSwapped, this, &Host::tidy, Qt::DirectConnection);          // after it
  }
  struct Shown { LayerPtr layer; std::shared_ptr<VideoSurface> surface; wl_subsurface* sub = nullptr; QPoint at; bool top = false, wanted = true; };
  void look() {
    Way* way = Way::get();
    auto* native = m_w->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    wl_surface* parent = native ? native->surface() : nullptr;
    if (!way || !parent) return;
    if (native != m_native) {
      m_native = native;   // a window hidden and shown again has another surface, perhaps at the same address
      connect(native, &QNativeInterface::Private::QWaylandWindow::surfaceDestroyed, this, [this] { m_gone = true; }, Qt::DirectConnection);
      m_gone = true;
    }
    if (m_gone.exchange(false) || parent != m_parent) { clear(); m_parent = parent; }
    const qreal r = m_w->effectiveDevicePixelRatio(); const QMargins m = m_w->frameMargins();   // (margins: a title bar Qt draws itself is on the same surface)
    const QRectF all(QPointF(0, 0), QSizeF(m_w->size()));
    for (Shown& s : m_shown) s.wanted = false;
    bool moving = false;
    for (const LayerPtr& l : layers) {
      const QRectF a = l->item->mapRectToScene(l->item->boundingRect());
      const bool seen = l->item->isVisible() && a.intersects(all) && m_w->isExposed();
      // Whole units, as places are given; what is too much lies under the hole's edge. In pixels: as the compositor rounds them.
      const int x = qFloor(a.x() + 0.01), y = qFloor(a.y() + 0.01), w = qCeil(a.right() - 0.01) - x, h = qCeil(a.bottom() - 0.01) - y;
      const bool shows = seen && w > 0 && h > 0;
      l->player->setArea(qRound((x + w) * r) - qRound(x * r), qRound((y + h) * r) - qRound(y * r), w, h, shows);
      const auto surface = l->player->surface();
      if (!shows || !surface) continue;
      moving = moving || l->player->moving();
      const bool top = a.contains(all.adjusted(1, 1, -1, -1)) && !covered(l->item);
      if (!m_black && way->pixels) black(way, parent);
      auto s = std::find_if(m_shown.begin(), m_shown.end(), [&](const Shown& k) { return k.layer == l && k.surface == surface; });
      if (s == m_shown.end()) {
        // (Moved from another window: its place there goes first, a surface has one.)
        Shown n{l, surface}; n.sub = wl_subcompositor_get_subsurface(way->subcompositor, surface->surface, parent); wl_subsurface_set_desync(n.sub);
        if (!top) wl_subsurface_place_below(n.sub, parent);
        n.top = top; n.at = QPoint(-1 << 20, 0); m_shown.push_back(n); s = m_shown.end() - 1;
      }
      s->wanted = true;
      if (s->top != top) { if (top) wl_subsurface_place_above(s->sub, parent); else wl_subsurface_place_below(s->sub, parent); s->top = top; }
      if (const QPoint at(x + m.left(), y + m.top()); at != s->at) { wl_subsurface_set_position(s->sub, at.x(), at.y()); s->at = at; }
    }
    if (moving != !!m_awake && way->idle) {   // (the player has Qt draw when it begins, stops or ends)
      if (moving) m_awake = zwp_idle_inhibit_manager_v1_create_inhibitor(way->idle, parent);
      else { zwp_idle_inhibitor_v1_destroy(m_awake); m_awake = nullptr; }
    }
    if (m_black && m_w->size() != m_size) {
      m_size = m_w->size(); wl_subsurface_set_position(m_blackSub, m.left(), m.top());
      wp_viewport_set_destination(m_blackView, std::max(1, m_size.width()), std::max(1, m_size.height())); wl_surface_commit(m_black);   // (taken with the parent's)
    }
  }
  void tidy() {   // what the picture just handed over no longer has
    for (Shown& s : m_shown) if (!s.wanted) wl_subsurface_destroy(s.sub);
    m_shown.erase(std::remove_if(m_shown.begin(), m_shown.end(), [](const Shown& s) { return !s.wanted; }), m_shown.end());
  }
  void clear() {
    for (Shown& s : m_shown) wl_subsurface_destroy(s.sub);
    m_shown.clear(); m_size = {};
    if (m_awake) { zwp_idle_inhibitor_v1_destroy(m_awake); m_awake = nullptr; }
    if (m_black) { wl_subsurface_destroy(m_blackSub); wp_viewport_destroy(m_blackView); wl_surface_destroy(m_black); wl_buffer_destroy(m_blackPixel); m_black = nullptr; }
  }
  void black(Way* way, wl_surface* parent) {   // one black pixel, as large as the window
    m_black = wl_compositor_create_surface(way->compositor); m_blackView = wp_viewporter_get_viewport(way->viewporter, m_black);
    wl_region* none = wl_compositor_create_region(way->compositor); wl_surface_set_input_region(m_black, none); wl_region_destroy(none);
    m_blackPixel = wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(way->pixels, 0, 0, 0, 0xffffffff); wl_surface_attach(m_black, m_blackPixel, 0, 0); wl_surface_damage_buffer(m_black, 0, 0, 1, 1);
    m_blackSub = wl_subcompositor_get_subsurface(way->subcompositor, m_black, parent); wl_subsurface_place_below(m_blackSub, parent);
    for (Shown& s : m_shown) wl_subsurface_place_below(m_blackSub, s.surface->surface);
    m_size = {};
  }
  QQuickWindow* m_w; QPointer<QObject> m_native; std::atomic<bool> m_gone{false}; wl_surface* m_parent = nullptr;   // the parent is only compared
  std::vector<Shown> m_shown; QSize m_size;
  wl_surface* m_black = nullptr; wl_subsurface* m_blackSub = nullptr; wp_viewport* m_blackView = nullptr; wl_buffer* m_blackPixel = nullptr;
  zwp_idle_inhibitor_v1* m_awake = nullptr;   // while a video plays in sight: the screen neither dims nor locks
};
}

NativeSurface::NativeSurface(QQuickItem* item, NativePlayer* player) : m_item(item), m_layer(new Layer{item, player}) {
  connect(item, &QQuickItem::windowChanged, this, &NativeSurface::enter);
  enter(item->window());
}
NativeSurface::~NativeSurface() { enter(nullptr); }

void NativeSurface::enter(QQuickWindow* w) {
  // (The drawing thread reads the list only while this one waits for it.)
  if (auto* h = static_cast<Host*>(m_host.data())) { auto& l = h->layers; l.erase(std::remove(l.begin(), l.end(), m_layer), l.end()); m_layer->player->setArea(0, 0, 0, 0, false); }
  m_host = nullptr;
  if (!w) return;
  m_layer = std::make_shared<Layer>(Layer{m_layer->item, m_layer->player});   // each window's drawing thread has its own
  auto* h = Host::of(w); h->layers.push_back(m_layer); m_host = h;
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
