#include "nativesurface.h"
#include "nativeplayer.h"
#include <QPointer>
#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <private/qquickwindow_p.h>
#include <private/qrhid3d11_p.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>
#include <vector>
template <class T> using Com = Microsoft::WRL::ComPtr<T>;

struct NativeSurface::Layer {
  QQuickItem* item; NativePlayer* player;   // the GUI's thread; Qt's drawing thread while that waits
  Com<IUnknown> chain; Com<IDCompositionVisual> visual;        // Qt's drawing thread; the player can come to have another chain
};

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
class Host : public QObject {
 public:
  using LayerPtr = std::shared_ptr<NativeSurface::Layer>;
  static Host* of(QQuickWindow* w) {
    for (QObject* c : w->children()) if (auto* h = dynamic_cast<Host*>(c)) return h;
    return new Host(w);
  }
  std::vector<LayerPtr> layers;

 private:
  explicit Host(QQuickWindow* w) : QObject(w), m_w(w) {
    connect(w, &QQuickWindow::afterSynchronizing, this, &Host::look, Qt::DirectConnection);   // the GUI's thread waits
    connect(w, &QQuickWindow::frameSwapped, this, &Host::place, Qt::DirectConnection);         // with Qt's picture of the same moment
  }
  struct Place { LayerPtr layer; float x, y, w, h; };
  void look() {
    m_next.clear(); m_alone = false;
    const qreal r = m_w->effectiveDevicePixelRatio();
    const QRectF all(QPointF(0, 0), QSizeF(m_w->size())); void* const monitor = MonitorFromWindow(reinterpret_cast<HWND>(m_w->winId()), MONITOR_DEFAULTTONEAREST);
    for (const LayerPtr& l : layers) {
      const QRectF a = l->item->mapRectToScene(l->item->boundingRect());
      const bool seen = l->item->isVisible() && a.intersects(all) && m_w->isExposed();
      const int x = qRound(a.x() * r), y = qRound(a.y() * r), w = qRound(a.right() * r) - x, h = qRound(a.bottom() * r) - y;
      l->player->setArea(w, h, seen && w > 0 && h > 0, monitor);
      Com<IUnknown> c; c.Attach(static_cast<IUnknown*>(l->player->swapChain()));
      if (c != l->chain) { l->chain = c; l->visual.Reset(); }
      if (!seen || !c) continue;
      m_next.push_back({l, float(x), float(y), float(w), float(h)});
      m_alone = m_alone || (a.contains(all.adjusted(1, 1, -1, -1)) && !covered(l->item));
    }
  }
  struct Reach : QD3D11SwapChain { static QRhiImplementation* rhi(QD3D11SwapChain* c) { return c->*&Reach::m_rhi; } };   // (a protected field)
  void place() {
    if (m_failed) return;
    auto* s = static_cast<QD3D11SwapChain*>(QQuickWindowPrivate::get(m_w)->swapchain);
    if (!s) return;
    if (m_next.empty() && !m_qt) return;   // no video yet: Qt's window is left as it is
    if (m_w->rendererInterface()->graphicsApi() != QSGRendererInterface::Direct3D11 || !s->dcompVisual || !s->dcompTarget) { m_failed = true; playerSay("the video cannot be put under Qt's picture"); return; }
    auto* dev = static_cast<QRhiD3D11*>(Reach::rhi(s))->dcompDevice;
    bool tree = false;
    if (m_qt.Get() != s->dcompVisual) {   // Qt has made its swap chain, perhaps again
      m_qt = s->dcompVisual; tree = true;
      for (Place& p : m_next) p.layer->visual.Reset();   // (its device may be another too)
      dev->CreateVisual(&m_root); black(dev, s);
      s->dcompTarget->SetRoot(m_root.Get());
    }
    std::vector<IDCompositionVisual*> now;
    for (Place& p : m_next) {
      auto& v = p.layer->visual;
      if (!v) { dev->CreateVisual(&v); v->SetContent(p.layer->chain.Get()); }
      v->SetOffsetX(p.x); v->SetOffsetY(p.y); v->SetClip(D2D1_RECT_F{0, 0, p.w, p.h});
      now.push_back(v.Get());
    }
    if (!m_alone) now.push_back(m_qt.Get());
    if (tree || now != m_now) {
      m_root->RemoveAllVisuals();
      if (m_black) m_root->AddVisual(m_black.Get(), TRUE, nullptr);
      IDCompositionVisual* below = m_black.Get();
      for (auto* v : now) { m_root->AddVisual(v, TRUE, below); below = v; }
      m_now = now; m_held.clear(); for (auto* v : now) m_held.emplace_back(v);
    }
    dev->Commit();
  }
  void black(IDCompositionDevice* dev, QD3D11SwapChain* s) {   // a small black picture, made as large as any screen
    Com<IDXGIFactory2> f; auto* d3d = static_cast<QRhiD3D11*>(Reach::rhi(s))->dev;
    Com<IDXGIDevice> dx; Com<IDXGIAdapter> ad; d3d->QueryInterface(IID_PPV_ARGS(&dx)); dx->GetAdapter(&ad); ad->GetParent(IID_PPV_ARGS(&f));
    DXGI_SWAP_CHAIN_DESC1 c{}; c.Width = c.Height = 16; c.Format = DXGI_FORMAT_B8G8R8A8_UNORM; c.SampleDesc.Count = 1; c.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; c.BufferCount = 2; c.Scaling = DXGI_SCALING_STRETCH; c.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; c.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    if (FAILED(f->CreateSwapChainForComposition(d3d, &c, nullptr, &m_blackChain))) return;
    Com<ID3D11DeviceContext> ctx; d3d->GetImmediateContext(&ctx);
    Com<ID3D11Texture2D> b; Com<ID3D11RenderTargetView> v; m_blackChain->GetBuffer(0, IID_PPV_ARGS(&b)); d3d->CreateRenderTargetView(b.Get(), nullptr, &v);
    const float k[4] = {0, 0, 0, 1}; ctx->ClearRenderTargetView(v.Get(), k); m_blackChain->Present(0, 0);
    dev->CreateVisual(&m_black); m_black->SetContent(m_blackChain.Get());
    const D2D_MATRIX_3X2_F big{{{1024, 0, 0, 1024, 0, 0}}}; m_black->SetTransform(big);
  }
  QQuickWindow* m_w; std::vector<Place> m_next; bool m_alone = false, m_failed = false;
  Com<IDCompositionVisual> m_qt, m_root, m_black; Com<IDXGISwapChain1> m_blackChain;   // m_qt held: a new one is never at its address
  std::vector<IDCompositionVisual*> m_now; std::vector<Com<IDCompositionVisual>> m_held;
};
}

NativeSurface::NativeSurface(QQuickItem* item, NativePlayer* player) : m_item(item), m_layer(new Layer{item, player}) {
  connect(item, &QQuickItem::windowChanged, this, &NativeSurface::enter);
  enter(item->window());
}
NativeSurface::~NativeSurface() { enter(nullptr); }

void NativeSurface::enter(QQuickWindow* w) {
  // (The drawing thread reads the list only while this one waits for it.)
  if (auto* h = static_cast<Host*>(m_host.data())) { auto& l = h->layers; l.erase(std::remove(l.begin(), l.end(), m_layer), l.end()); m_layer->player->setArea(0, 0, false); }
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
