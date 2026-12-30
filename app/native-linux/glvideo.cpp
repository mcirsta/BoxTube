#include "glvideo.h"
#include "../player/reader.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <drm_fourcc.h>
#include <va/va.h>
#include <va/va_drm.h>
#include <wayland-egl.h>
extern "C" {
#include <libavutil/hwcontext_drm.h>
}

namespace {
template <class F> F proc(const char* name) { return reinterpret_cast<F>(eglGetProcAddress(name)); }
bool among(const char* all, const char* one) {
  const size_t n = strlen(one);
  for (const char* p = all; p && (p = strstr(p, one)); p += n) if ((p == all || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return true;
  return false;
}
EGLDisplay displayOf(wl_display* d) {   // Qt's own: the same connection gives the same one. Never terminated here, it would be for Qt too
  const EGLDisplay e = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, d, nullptr);
  return e != EGL_NO_DISPLAY && eglInitialize(e, nullptr, nullptr) ? e : EGL_NO_DISPLAY;
}
std::string renderNode(EGLDisplay e) {   // the card OpenGL draws with, which is to decode as well
  const auto display = proc<PFNEGLQUERYDISPLAYATTRIBEXTPROC>("eglQueryDisplayAttribEXT"); const auto device = proc<PFNEGLQUERYDEVICESTRINGEXTPROC>("eglQueryDeviceStringEXT");
  EGLAttrib d = 0; const char* n = display && device && display(e, EGL_DEVICE_EXT, &d) ? device(reinterpret_cast<EGLDeviceEXT>(d), EGL_DRM_RENDER_NODE_FILE_EXT) : nullptr;
  return n ? n : "";
}

const char kVertex[] = R"(#version 300 es
out highp vec2 at;
void main() { at = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); gl_Position = vec4(at * vec2(2.0, -2.0) + vec2(-1.0, 1.0), 0.0, 1.0); }
)";
// The Windows player's shader (app/native-win/d3d11video.cpp), in GLSL.
// Taps: seen from a pixel on the screen, the part of the picture it covers is looked at in taps x taps places, each the mean
// of four texels (the sampler's), so that every texel counts when the picture is made smaller. Made larger, the picture is
// drawn with a sharper curve (Catmull-Rom, in five looks instead of sixteen).
const char kFragment[] = R"(#version 300 es
precision highp float; precision highp int; precision highp sampler2D;
uniform vec4 r, g, b; uniform vec2 size, perPixel, crop; uniform int taps, chromaTaps, nv12, curve, glow; uniform float chromaShift, from, to;
uniform sampler2D py, pu, pv;
in vec2 at; out vec4 colour;
float luma(vec2 uv) {
  if (taps > 0) { float t = 0.0; for (int y = 0; y < taps; y++) for (int x = 0; x < taps; x++) t += textureLod(py, uv + (vec2(x, y) + 0.5 - float(taps) * 0.5) / float(taps) * perPixel, 0.0).r; return t / float(taps * taps); }
  vec2 p = uv * size, c = floor(p - 0.5) + 0.5, f = p - c;
  vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f), w12 = w1 + w2;
  vec2 a = (c - 1.0) / size, m = (c + w2 / w12) / size, d = (c + 2.0) / size;
  float t = textureLod(py, vec2(m.x, a.y), 0.0).r * w12.x * w0.y + textureLod(py, vec2(a.x, m.y), 0.0).r * w0.x * w12.y + textureLod(py, m, 0.0).r * w12.x * w12.y
          + textureLod(py, vec2(d.x, m.y), 0.0).r * w3.x * w12.y + textureLod(py, vec2(m.x, d.y), 0.0).r * w12.x * w3.y;
  return t / (w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y);
}
vec2 chroma(vec2 uv) {
  vec2 t = vec2(0.0); uv.x += chromaShift;
  for (int y = 0; y < chromaTaps; y++) for (int x = 0; x < chromaTaps; x++) {
    vec2 q = uv + (vec2(x, y) + 0.5 - float(chromaTaps) * 0.5) / float(chromaTaps) * perPixel;
    t += nv12 != 0 ? textureLod(pu, q, 0.0).rg : vec2(textureLod(pu, q, 0.0).r, textureLod(pv, q, 0.0).r);
  }
  return t / float(chromaTaps * chromaTaps);
}
// HDR. PQ (SMPTE ST 2084): 1 is 10000 cd/m2. HLG (ARIB STD-B67): as BT.2100 has it for a screen of 1000 cd/m2.
vec3 pq(vec3 l) { vec3 p = pow(clamp(l / 10000.0, 0.0, 1.0), vec3(0.1593017578125)); return pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), vec3(78.84375)); }
vec3 unpq(vec3 e) { vec3 p = pow(clamp(e, 0.0, 1.0), vec3(1.0 / 78.84375)); return 10000.0 * pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), vec3(1.0 / 0.1593017578125)); }
vec3 unhlg(vec3 e) {
  e = clamp(e, 0.0, 1.0); vec3 s = mix((exp((e - 0.55991073) / 0.17883277) + 0.28466892) / 12.0, e * e / 3.0, vec3(lessThanEqual(e, vec3(0.5))));
  return 1000.0 * pow(max(dot(s, vec3(0.2627, 0.6780, 0.0593)), 1e-6), 0.2) * s;
}
// What is brighter than the screen can show is bent down under it, the rest left alone (BT.2390), by the brightest of the
// three so that colours keep their hue. from, to: the brightest in the picture and on the screen, as PQ.
vec3 fit(vec3 l) {
  float m = max(max(l.r, l.g), max(l.b, 1e-4)), top = to / from, k = 1.5 * top - 0.5, e = min(pq(vec3(m)).x / from, 1.0);
  if (top >= 1.0 || e <= k) return l;
  float t = (e - k) / (1.0 - k), t2 = t * t, t3 = t2 * t;
  return l * (unpq(vec3((((2.0 * t3 - 3.0 * t2 + 1.0) * k + (t3 - 2.0 * t2 + t) * (1.0 - k) + (3.0 * t2 - 2.0 * t3) * top) * from))).x / m);
}
void main() {
  vec2 uv = at * crop; vec4 c = vec4(luma(uv), chroma(uv), 1.0); vec3 o = vec3(dot(r, c), dot(g, c), dot(b, c));
  if (curve == 0) { colour = vec4(o, 1.0); return; }
  o = fit(curve == 1 ? unpq(o) : unhlg(o));
  if (glow != 0) { colour = vec4(pq(o), 1.0); return; }
  o = vec3(dot(o, vec3(1.6605, -0.5876, -0.0728)), dot(o, vec3(-0.1246, 1.1329, -0.0083)), dot(o, vec3(-0.0182, -0.1006, 1.1187)));   // BT.2020 to BT.709
  colour = vec4(pow(clamp(o / 203.0, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);   // 203 cd/m2: white in HDR (BT.2408)
}
)";
enum { R, G, B, Size, PerPixel, Crop, Taps, ChromaTaps, Nv12, Curve, Glow, ChromaShift, From, To, Py, Pu, Pv };
const char* const kUniforms[] = {"r", "g", "b", "size", "perPixel", "crop", "taps", "chromaTaps", "nv12", "curve", "glow", "chromaShift", "from", "to", "py", "pu", "pv"};
double pq(double l) { const double p = std::pow(l / 10000, 0.1593017578125); return std::pow((0.8359375 + 18.8515625 * p) / (1 + 18.6875 * p), 78.84375); }

// YUV to RGB with the levels taken in; `scale` makes the samples' largest value 1.
struct Rows { float r[4], g[4], b[4]; };
Rows matrix(const Picture& p, double scale) {
  double kr = 0.2126, kb = 0.0722;
  if (p.matrix == AVCOL_SPC_SMPTE170M || p.matrix == AVCOL_SPC_BT470BG) { kr = 0.299; kb = 0.114; }
  else if (p.matrix == AVCOL_SPC_BT2020_NCL || p.matrix == AVCOL_SPC_BT2020_CL) { kr = 0.2627; kb = 0.0593; }
  const double kg = 1 - kr - kb, unit = 1 << (p.bits - 8), top = (1 << p.bits) - 1;
  const double y0 = p.full ? 0 : 16 * unit / top, ys = p.full ? 1 : top / (219 * unit), c0 = 128 * unit / top, cs = p.full ? 1 : top / (224 * unit);
  const auto row = [&](float* o, double u, double v) { o[0] = float(ys * scale); o[1] = float(u * cs * scale); o[2] = float(v * cs * scale); o[3] = float(-y0 * ys - (u + v) * c0 * cs); };
  Rows m; row(m.r, 0, 2 * (1 - kr)); row(m.g, -2 * kb * (1 - kb) / kg, -2 * kr * (1 - kr) / kg); row(m.b, 2 * (1 - kb), 0);
  return m;
}
void plainTexture() {
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
}

GLVideo::~GLVideo() {
  target(nullptr);
  av_buffer_unref(&m_hw.device);
  for (void* c : {m_brings, m_shows}) if (c) eglDestroyContext(m_display, c);   // with all that was made in them
}

bool GLVideo::open(wl_display* display, std::string& err) {
  if (m_shows) return true;
  m_display = displayOf(display);
  if (!m_display) { err = "no EGL"; return false; }
  const char* can = eglQueryString(m_display, EGL_EXTENSIONS);
  if (!among(can, "EGL_KHR_no_config_context") || !among(can, "EGL_KHR_surfaceless_context")) { err = "EGL lacks what the player needs"; return false; }
  m_resets = among(can, "EGL_EXT_create_context_robustness");
  eglBindAPI(EGL_OPENGL_ES_API);
  const EGLint want[] = {EGL_CONTEXT_MAJOR_VERSION, 3, m_resets ? EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY_EXT : EGL_NONE, EGL_LOSE_CONTEXT_ON_RESET_EXT, EGL_NONE};
  m_shows = eglCreateContext(m_display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, want);
  if (m_shows) m_brings = eglCreateContext(m_display, EGL_NO_CONFIG_KHR, m_shows, want);
  if (!m_brings || !eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_shows)) { err = "no OpenGL ES 3"; return false; }
  const char* gl = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
  m_norm16 = among(gl, "GL_EXT_texture_norm16");

  m_program = glCreateProgram();
  for (const auto& [kind, text] : {std::pair<GLenum, const char*>{GL_VERTEX_SHADER, kVertex}, {GL_FRAGMENT_SHADER, kFragment}}) {
    const GLuint s = glCreateShader(kind); glShaderSource(s, 1, &text, nullptr); glCompileShader(s); glAttachShader(m_program, s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char why[1024] = ""; glGetShaderInfoLog(s, sizeof why, nullptr, why); err = why[0] ? why : "the shader does not compile"; return false; }
    glDeleteShader(s);
  }
  glLinkProgram(m_program); GLint ok = 0; glGetProgramiv(m_program, GL_LINK_STATUS, &ok);
  if (!ok) { err = "the shader does not link"; return false; }
  for (int i = 0; i < 17; i++) m_at[i] = glGetUniformLocation(m_program, kUniforms[i]);
  glUseProgram(m_program); for (int i = 0; i < 3; i++) glUniform1i(m_at[Py + i], i);
  glGenVertexArrays(1, &m_array); glBindVertexArray(m_array);
  glDisable(GL_DITHER);

  const std::string node = renderNode(m_display);
  if (!node.empty() && among(can, "EGL_EXT_image_dma_buf_import") && among(gl, "GL_OES_EGL_image")) {
    if (av_hwdevice_ctx_create(&m_hw.device, AV_HWDEVICE_TYPE_VAAPI, node.c_str(), nullptr, 0) >= 0) m_hw.format = AV_PIX_FMT_VAAPI; else m_hw.device = nullptr;
  }
  static std::once_flag once;
  std::call_once(once, [&] { playerSay("player: %s, %s; decoding on the card: %s", reinterpret_cast<const char*>(glGetString(GL_RENDERER)), node.empty() ? "no render node" : node.c_str(), m_hw.device ? "VA-API" : "none"); });
  m_timed = getenv("BOXTUBE_ABR_LOG") && among(gl, "GL_EXT_disjoint_timer_query");
  if (m_timed) glGenQueries(6, m_queries);
  return true;
}

bool GLVideo::enter() { eglBindAPI(EGL_OPENGL_ES_API); return eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_brings); }
void GLVideo::leave() { if (const EGLDisplay d = eglGetCurrentDisplay()) eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); }

bool GLVideo::target(wl_surface* on, bool ten, int width, int height) {
  if (m_surface) {
    if (eglGetCurrentContext() == m_shows) eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_shows);
    eglDestroySurface(m_display, m_surface); m_surface = nullptr;
  }
  if (m_window) { wl_egl_window_destroy(m_window); m_window = nullptr; }
  if (!on) return true;
  // Without transparency, so that the compositor need not look at what is under it.
  const EGLint want[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
  EGLConfig all[256], best = nullptr; EGLint n = 0; eglChooseConfig(m_display, want, all, 256, &n);
  const auto of = [&](EGLConfig c, EGLint what) { EGLint v = 0; eglGetConfigAttrib(m_display, c, what, &v); return v; };
  for (int alpha : {0, ten ? 2 : 8}) for (int i = 0; i < n && !best; i++) {
    const int bits = ten ? 10 : 8;
    if (of(all[i], EGL_RED_SIZE) == bits && of(all[i], EGL_GREEN_SIZE) == bits && of(all[i], EGL_BLUE_SIZE) == bits && of(all[i], EGL_ALPHA_SIZE) == alpha && !of(all[i], EGL_SAMPLES)) best = all[i];
  }
  if (!best) return false;
  m_window = wl_egl_window_create(on, width, height);
  m_surface = m_window ? eglCreatePlatformWindowSurface(m_display, best, m_window, nullptr) : nullptr;
  if (!m_surface || !eglMakeCurrent(m_display, m_surface, m_surface, m_shows)) { target(nullptr); return false; }
  eglSwapInterval(m_display, 0);   // the player waits by itself
  return true;
}

bool GLVideo::lost() {
  if (!m_lost && m_resets && eglGetCurrentContext()) {
    static const auto status = proc<PFNGLGETGRAPHICSRESETSTATUSEXTPROC>("glGetGraphicsResetStatusEXT");
    if (status && status() != GL_NO_ERROR) m_lost = true;
  }
  return m_lost;
}
bool GLVideo::swap() { if (m_surface && eglSwapBuffers(m_display, m_surface)) return true; if (eglGetError() == EGL_CONTEXT_LOST) m_lost = true; return false; }

std::shared_ptr<CardPicture> GLVideo::fresh(int w, int h, int bits, int views) {
  std::unique_ptr<CardPicture> c; std::vector<std::unique_ptr<CardPicture>> old;
  {
    std::lock_guard<std::mutex> g(m_pool->lock); auto& f = m_pool->free;
    for (auto& x : f) if (!c && x->width == w && x->height == h && x->bits == bits && x->views == views) c = std::move(x); else if (x->width != w || x->height != h || x->bits != bits || x->views != views) old.push_back(std::move(x));
    f.erase(std::remove(f.begin(), f.end(), nullptr), f.end());
  }
  for (auto& x : old) { glDeleteTextures(3, x->plane); if (x->filled) glDeleteSync(static_cast<GLsync>(x->filled)); }
  if (!c) {
    c = std::make_unique<CardPicture>(); c->width = w; c->height = h; c->bits = bits; c->views = views;
    glGenTextures(views, c->plane);
    for (int i = 0; i < views; i++) {
      glBindTexture(GL_TEXTURE_2D, c->plane[i]); plainTexture();
      if (views == 3) glTexStorage2D(GL_TEXTURE_2D, 1, bits > 8 ? GL_R16_EXT : GL_R8, i ? (w + 1) / 2 : w, i ? (h + 1) / 2 : h);
    }
  }
  if (c->filled) { glDeleteSync(static_cast<GLsync>(c->filled)); c->filled = nullptr; }
  return {c.release(), [pool = m_pool](CardPicture* x) { x->picture = {}; std::lock_guard<std::mutex> g(pool->lock); pool->free.emplace_back(x); }};
}

// Decoded on the card: its memory, seen as two textures. Nothing is copied.
std::shared_ptr<CardPicture> GLVideo::import(Picture p) {
  static const auto create = proc<PFNEGLCREATEIMAGEKHRPROC>("eglCreateImageKHR"); static const auto destroy = proc<PFNEGLDESTROYIMAGEKHRPROC>("eglDestroyImageKHR");
  static const auto into = proc<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>("glEGLImageTargetTexture2DOES");
  const auto* f = static_cast<const AVFrame*>(p.texture); const auto* frames = reinterpret_cast<const AVHWFramesContext*>(f->hw_frames_ctx->data);
  AVFrame* m = av_frame_alloc(); m->format = AV_PIX_FMT_DRM_PRIME; std::shared_ptr<CardPicture> c;
  if (av_hwframe_map(m, f, AV_HWFRAME_MAP_READ) >= 0) {   // (READ: waits until it is decoded)
    const auto* d = reinterpret_cast<const AVDRMFrameDescriptor*>(m->data[0]);
    if (d->nb_layers == 2) c = fresh(frames->width, frames->height, p.bits, 2);
    for (int i = 0; c && i < 2; i++) {
      const AVDRMLayerDescriptor& l = d->layers[i]; std::vector<EGLint> a = {EGL_WIDTH, i ? (c->width + 1) / 2 : c->width, EGL_HEIGHT, i ? (c->height + 1) / 2 : c->height, EGL_LINUX_DRM_FOURCC_EXT, EGLint(l.format)};
      static const EGLint names[3][5] = {{EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
        {EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
        {EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT}};
      for (int k = 0; k < std::min(l.nb_planes, 3); k++) {
        const AVDRMPlaneDescriptor& s = l.planes[k]; const AVDRMObjectDescriptor& o = d->objects[s.object_index];
        a.insert(a.end(), {names[k][0], o.fd, names[k][1], EGLint(s.offset), names[k][2], EGLint(s.pitch)});
        if (o.format_modifier != DRM_FORMAT_MOD_INVALID) a.insert(a.end(), {names[k][3], EGLint(o.format_modifier & 0xffffffff), names[k][4], EGLint(o.format_modifier >> 32)});
      }
      a.push_back(EGL_NONE);
      const EGLImageKHR image = create(m_display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, a.data());
      if (!image) { playerSay("player: the decoder's picture cannot be drawn (%x)", unsigned(eglGetError())); c = nullptr; break; }
      glBindTexture(GL_TEXTURE_2D, c->plane[i]); into(GL_TEXTURE_2D, image);
      destroy(m_display, image);   // the texture keeps it
    }
  }
  av_frame_free(&m);
  if (c) c->picture = std::move(p);
  return c;
}

std::shared_ptr<CardPicture> GLVideo::bring(Picture p) {
  std::shared_ptr<CardPicture> c;
  if (p.texture) c = import(std::move(p));
  else {
    if (p.bits > 8 && !m_norm16) return nullptr;
    c = fresh(p.width, p.height, p.bits, 3);
    // Written into memory the card reads by itself: the thread that shows is not held up.
    Staging& s = m_staging[m_next]; m_next = (m_next + 1) % 3;
    const size_t sample = p.bits > 8 ? 2 : 1; size_t row[3], at[3], size = 0; int rows[3];
    for (int i = 0; i < 3; i++) { row[i] = size_t(i ? (p.width + 1) / 2 : p.width) * sample; rows[i] = i ? (p.height + 1) / 2 : p.height; at[i] = size; size = (size + row[i] * size_t(rows[i]) + 255) & ~size_t(255); }
    if (!s.buffer) glGenBuffers(1, &s.buffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, s.buffer);
    if (s.size != size) { glBufferData(GL_PIXEL_UNPACK_BUFFER, GLsizeiptr(size), nullptr, GL_STREAM_DRAW); s.size = size; }
    auto* to = static_cast<uint8_t*>(glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, GLsizeiptr(size), GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT));
    if (to) for (int i = 0; i < 3; i++) {
      if (p.stride[i] == ptrdiff_t(row[i])) memcpy(to + at[i], p.plane[i], row[i] * size_t(rows[i]));
      else for (int y = 0; y < rows[i]; y++) memcpy(to + at[i] + size_t(y) * row[i], p.plane[i] + y * p.stride[i], row[i]);
    }
    const bool ok = to && glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (ok) for (int i = 0; i < 3; i++) { glBindTexture(GL_TEXTURE_2D, c->plane[i]); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, GLsizei(row[i] / sample), rows[i], GL_RED, sample == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE, reinterpret_cast<void*>(at[i])); }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (!ok) return nullptr;
    p.hold.reset(); for (auto*& q : p.plane) q = nullptr;   // the decoder has its memory back
    c->picture = std::move(p);
  }
  if (!c) return nullptr;
  c->filled = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0); glFlush();
  return c;
}

void GLVideo::timing(bool begin) {
  if (!m_timed) return;
  static const auto result = proc<PFNGLGETQUERYOBJECTUI64VEXTPROC>("glGetQueryObjectui64vEXT");
  if (!begin) { glEndQuery(GL_TIME_ELAPSED_EXT); m_asked[m_query] = true; m_query = (m_query + 1) % 6; return; }
  if (m_asked[m_query]) {
    GLuint there = 0; GLuint64 ns = 0; glGetQueryObjectuiv(m_queries[m_query], GL_QUERY_RESULT_AVAILABLE, &there);
    if (there && result) { result(m_queries[m_query], GL_QUERY_RESULT, &ns); const double ms = double(ns) / 1e6; m_ms = m_ms > 0 ? m_ms * 0.95 + ms * 0.05 : ms; }
  }
  glBeginQuery(GL_TIME_ELAPSED_EXT, m_queries[m_query]);
}

void GLVideo::draw(int width, int height, const CardPicture* c, double peak) {
  if (m_window) wl_egl_window_resize(m_window, width, height, 0, 0);
  timing(true);
  glViewport(0, 0, width, height); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
  if (c && c->picture.width > 0 && c->picture.height > 0) {
    const Picture& p = c->picture;
    if (c->filled) { glWaitSync(static_cast<GLsync>(c->filled), 0, GL_TIMEOUT_IGNORED); glDeleteSync(static_cast<GLsync>(c->filled)); c->filled = nullptr; }
    const double fit = std::min(double(width) / p.width, double(height) / p.height);
    const int w = int(std::min<double>(width, std::round(p.width * fit))), h = int(std::min<double>(height, std::round(p.height * fit)));
    const int top = (height - h) / 2;
    glViewport((width - w) / 2, height - top - h, w, h);   // (OpenGL counts from the bottom)
    // Samples as the texture gives them: 10 bits in the low end of 16 (from memory) or in the high end (the card's own).
    const Rows m = matrix(p, p.bits == 8 ? 1 : c->views == 2 ? 65535.0 / (1023 * 64) : 65535.0 / 1023);
    glUniform4fv(m_at[R], 1, m.r); glUniform4fv(m_at[G], 1, m.g); glUniform4fv(m_at[B], 1, m.b);
    glUniform2f(m_at[Size], float(c->width), float(c->height));
    glUniform2f(m_at[Crop], float(double(p.width) / c->width), float(double(p.height) / c->height));
    glUniform2f(m_at[PerPixel], float(double(p.width) / w / c->width), float(double(p.height) / h / c->height));
    const double smaller = std::max(double(p.width) / w, double(p.height) / h);
    glUniform1i(m_at[Taps], smaller > 1.02 ? std::clamp(int(std::ceil(smaller / 2 + 0.49)), 1, 6) : fit == 1 ? 1 : 0);
    glUniform1i(m_at[ChromaTaps], std::clamp(int(std::ceil(smaller / 4)), 1, 3));
    glUniform1i(m_at[Nv12], c->views == 2); glUniform1f(m_at[ChromaShift], 0.5f / float(c->width));   // colour is sampled at the left of its two pixels
    const int curve = !p.hdr() ? 0 : p.transfer == AVCOL_TRC_SMPTE2084 ? 1 : 2;
    glUniform1i(m_at[Curve], curve); glUniform1i(m_at[Glow], peak > 0);
    glUniform1f(m_at[From], float(pq(curve == 1 && p.peak > 0 ? std::clamp(p.peak, 203.0, 10000.0) : 1000))); glUniform1f(m_at[To], float(pq(peak > 0 ? peak : 203)));
    for (int i = 0; i < 3; i++) { glActiveTexture(GLenum(GL_TEXTURE0 + i)); glBindTexture(GL_TEXTURE_2D, c->plane[i < c->views ? i : 0]); }
    glDrawArrays(GL_TRIANGLES, 0, 3);
  }
  timing(false);
}

CardDecodes cardDecodes(wl_display* display) {
  static const CardDecodes found = [&] {
    CardDecodes c; const EGLDisplay e = displayOf(display); const std::string node = e ? renderNode(e) : "";
    const int fd = node.empty() ? -1 : ::open(node.c_str(), O_RDWR | O_CLOEXEC); if (fd < 0) return c;
    const VADisplay va = vaGetDisplayDRM(fd); int major, minor;
    vaSetInfoCallback(va, nullptr, nullptr);
    if (va && vaInitialize(va, &major, &minor) == VA_STATUS_SUCCESS) {
      std::vector<VAProfile> all(size_t(vaMaxNumProfiles(va))); int n = 0; vaQueryConfigProfiles(va, all.data(), &n);
      for (int i = 0; i < n; i++) {
        std::vector<VAEntrypoint> ways(size_t(vaMaxNumEntrypoints(va))); int k = 0; vaQueryConfigEntrypoints(va, all[size_t(i)], ways.data(), &k);
        if (std::find(ways.begin(), ways.begin() + k, VAEntrypointVLD) == ways.begin() + k) continue;   // (it may only encode)
        switch (all[size_t(i)]) { case VAProfileH264High: c.h264 = true; break; case VAProfileVP9Profile0: c.vp9 = true; break; case VAProfileVP9Profile2: c.vp9Ten = true; break; case VAProfileAV1Profile0: c.av1 = true; break; default: break; }
      }
      vaTerminate(va);
    }
    close(fd); return c;
  }();
  return found;
}
