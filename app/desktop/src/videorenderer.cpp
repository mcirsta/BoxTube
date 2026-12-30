#include "videorenderer.h"
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSGSimpleTextureNode>
#include <QtQuick/qsgtexture_platform.h>
#include <mpv/render.h>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QtQuick/qquickopenglutils.h>
#include <mpv/render_gl.h>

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

VideoRenderer* VideoRenderer::create(QQuickWindow* window, std::shared_ptr<MpvCore> core) {
  if (window->rendererInterface()->graphicsApi() != QSGRendererInterface::OpenGL) return nullptr;
  auto* r = new GLRenderer(window, std::move(core));
  if (!r->init()) { delete r; r = nullptr; }
  return r;
}
