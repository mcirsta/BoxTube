// Draws libmpv's video into a texture on the Qt Quick window's own graphics device, which the scene graph then shows
// as is. Direct3D 11 (Windows default) or OpenGL (Linux default). Lives on Qt's render thread.
#pragma once
#include <QObject>
#include <QSize>
#include <memory>

class QQuickWindow;
class QSGSimpleTextureNode;
class QSGTexture;
struct mpv_handle;
struct mpv_render_context;
// The player handle; shared with the render context, which must be freed first.
struct MpvCore {
  mpv_handle* handle = nullptr;
  ~MpvCore();   // playeritem_mpv.cpp
};

class VideoRenderer : public QObject {
 public:
  // nullptr if the window's graphics API has no libmpv render path.
  static VideoRenderer* create(QQuickWindow* window, std::shared_ptr<MpvCore> core);
  ~VideoRenderer() override;
  // During the scene graph sync: matches the texture to the item's size in device pixels and puts it in the node.
  void updateNode(QSGSimpleTextureNode* node, QSize pixels);

 protected:
  VideoRenderer(QQuickWindow* window, std::shared_ptr<MpvCore> core);
  virtual bool makeTarget(QSize pixels) = 0;   // creates m_texture (and the native target) at this size
  virtual void dropTarget() = 0;
  virtual void renderTarget() = 0;             // mpv_render_context_render into the native target
  void attach(mpv_render_context* ctx);       // after the subclass created the render context
  void render();                               // window's beforeRendering

  QQuickWindow* m_window;
  std::shared_ptr<MpvCore> m_core;   // the player outlives its render context
  mpv_render_context* m_ctx = nullptr;
  QSGTexture* m_texture = nullptr;
  QSize m_size;
  bool m_fresh = false;   // new target: draw even without a new frame
};
