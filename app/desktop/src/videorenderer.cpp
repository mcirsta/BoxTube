#include "videorenderer.h"
#include "mpvitem.h"
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSGSimpleTextureNode>
#include <QtQuick/qsgtexture_platform.h>
#include <mpv/render.h>
#ifdef _WIN32
#include <d3d11.h>
#include <mpv/render_d3d11.h>
#endif
#if QT_CONFIG(opengl)
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QtQuick/qquickopenglutils.h>
#include <mpv/render_gl.h>
#endif

namespace {
// mpv has a new frame (any thread): ask the window for one; beforeRendering then draws it.
void onRenderUpdate(void* window) { QMetaObject::invokeMethod(static_cast<QQuickWindow*>(window), "update", Qt::QueuedConnection); }
}

VideoRenderer::VideoRenderer(QQuickWindow* window, std::shared_ptr<MpvCore> core) : m_window(window), m_core(std::move(core)) {
  connect(window, &QQuickWindow::beforeRendering, this, &VideoRenderer::render, Qt::DirectConnection);
  connect(window, &QQuickWindow::afterFrameEnd, this, [this] { if (m_ctx) mpv_render_context_report_swap(m_ctx); }, Qt::DirectConnection);
  connect(window, &QQuickWindow::sceneGraphInvalidated, this, [this] { delete this; }, Qt::DirectConnection);
}

VideoRenderer::~VideoRenderer() {
  if (m_ctx) mpv_render_context_free(m_ctx);   // before the subclass releases the device objects mpv drew with
  delete m_texture;
}

void VideoRenderer::attach(mpv_render_context* ctx) {
  m_ctx = ctx;
  mpv_render_context_set_update_callback(m_ctx, onRenderUpdate, m_window);
}

void VideoRenderer::updateNode(QSGSimpleTextureNode* node, QSize pixels) {
  if (pixels != m_size || !m_texture) {
    QSGTexture* old = m_texture;
    m_texture = nullptr;
    dropTarget();
    m_size = pixels;
    if (makeTarget(pixels)) m_fresh = true;
    node->setTexture(m_texture);
    delete old;   // only after the node lets go of it
  }
  node->markDirty(QSGNode::DirtyMaterial);
}

void VideoRenderer::render() {
  if (!m_ctx || !m_texture) return;
  const bool frame = mpv_render_context_update(m_ctx) & MPV_RENDER_UPDATE_FRAME;
  if (!frame && !m_fresh) return;
  m_fresh = false;
  m_window->beginExternalCommands();   // mpv leaves the device state changed; Qt re-applies its own afterwards
  renderTarget();
  m_window->endExternalCommands();
}

#ifdef _WIN32
namespace {
class D3D11Renderer : public VideoRenderer {
 public:
  D3D11Renderer(QQuickWindow* w, std::shared_ptr<MpvCore> core, ID3D11Device* dev) : VideoRenderer(w, std::move(core)), m_dev(dev) {}
  ~D3D11Renderer() override {
    if (m_ctx) { mpv_render_context_free(m_ctx); m_ctx = nullptr; }
    dropTarget();
  }
  bool init() {
    mpv_d3d11_init_params init{m_dev};
    mpv_render_param params[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_D3D11)},
                                 {MPV_RENDER_PARAM_D3D11_INIT_PARAMS, &init},
                                 {MPV_RENDER_PARAM_INVALID, nullptr}};
    mpv_render_context* ctx = nullptr;
    if (mpv_render_context_create(&ctx, m_core->handle, params) < 0) return false;
    attach(ctx);
    return true;
  }
 protected:
  bool makeTarget(QSize px) override {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = UINT(px.width()); d.Height = UINT(px.height()); d.MipLevels = 1; d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(m_dev->CreateTexture2D(&d, nullptr, &m_tex))) { m_tex = nullptr; return false; }
    m_texture = QNativeInterface::QSGD3D11Texture::fromNative(m_tex, m_window, px);
    return m_texture != nullptr;
  }
  void dropTarget() override { if (m_tex) { m_tex->Release(); m_tex = nullptr; } }
  void renderTarget() override {
    mpv_d3d11_fbo fbo{m_tex};
    mpv_render_param params[] = {{MPV_RENDER_PARAM_D3D11_FBO, &fbo}, {MPV_RENDER_PARAM_INVALID, nullptr}};
    mpv_render_context_render(m_ctx, params);
  }
 private:
  ID3D11Device* m_dev;   // Qt's
  ID3D11Texture2D* m_tex = nullptr;
};
}  // namespace
#endif

#if QT_CONFIG(opengl)
namespace {
void* glProc(void*, const char* name) {
  QOpenGLContext* g = QOpenGLContext::currentContext();
  return g ? reinterpret_cast<void*>(g->getProcAddress(QByteArray(name))) : nullptr;
}
class GLRenderer : public VideoRenderer {
 public:
  using VideoRenderer::VideoRenderer;
  ~GLRenderer() override {
    if (m_ctx) { mpv_render_context_free(m_ctx); m_ctx = nullptr; }
    dropTarget();
  }
  bool init() {
    mpv_opengl_init_params gl{glProc, nullptr};
    mpv_render_param params[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_OPENGL)},
                                 {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
                                 {MPV_RENDER_PARAM_INVALID, nullptr}};
    mpv_render_context* ctx = nullptr;
    if (mpv_render_context_create(&ctx, m_core->handle, params) < 0) return false;
    attach(ctx);
    return true;
  }
 protected:
  bool makeTarget(QSize px) override {
    m_fbo = new QOpenGLFramebufferObject(px);
    if (!m_fbo->isValid()) { dropTarget(); return false; }
    m_texture = QNativeInterface::QSGOpenGLTexture::fromNative(m_fbo->texture(), m_window, px);
    return m_texture != nullptr;
  }
  void dropTarget() override { delete m_fbo; m_fbo = nullptr; }
  void renderTarget() override {
    QQuickOpenGLUtils::resetOpenGLState();   // mpv expects default state; Qt leaves blending, scissor and so on set
    mpv_opengl_fbo fbo{int(m_fbo->handle()), m_fbo->width(), m_fbo->height(), 0};
    int flip = 0;   // the scene graph samples the texture as OpenGL wrote it
    mpv_render_param params[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &fbo}, {MPV_RENDER_PARAM_FLIP_Y, &flip}, {MPV_RENDER_PARAM_INVALID, nullptr}};
    mpv_render_context_render(m_ctx, params);
  }
 private:
  QOpenGLFramebufferObject* m_fbo = nullptr;
};
}  // namespace
#endif

VideoRenderer* VideoRenderer::create(QQuickWindow* window, std::shared_ptr<MpvCore> core) {
  QSGRendererInterface* ri = window->rendererInterface();
  switch (ri->graphicsApi()) {
#ifdef _WIN32
    case QSGRendererInterface::Direct3D11: {
      auto* dev = static_cast<ID3D11Device*>(ri->getResource(window, QSGRendererInterface::DeviceResource));
      auto* r = dev ? new D3D11Renderer(window, std::move(core), dev) : nullptr;
      if (r && !r->init()) { delete r; r = nullptr; }
      return r;
    }
#endif
#if QT_CONFIG(opengl)
    case QSGRendererInterface::OpenGL: {
      auto* r = new GLRenderer(window, std::move(core));
      if (!r->init()) { delete r; r = nullptr; }
      return r;
    }
#endif
    default:
      return nullptr;
  }
}
