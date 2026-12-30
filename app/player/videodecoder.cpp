#include "videodecoder.h"
#include <algorithm>
#include <cstring>
#include <thread>
#include <dav1d/dav1d.h>
extern "C" {
#include <libavutil/hwcontext.h>
}

namespace {
constexpr int kHeld = 12;   // pictures the player may hold beside the decoder's own (on the card they come from a fixed pool)

// More than 16 gained nothing in 4K (AV1 and VP9, 16 cores).
int threads() { return int(std::clamp(std::thread::hardware_concurrency(), 2u, 16u)); }

// What the file says of its colours; without it, as usual for the size.
void colours(Picture& p, int matrix, int primaries, int transfer, bool full) {
  p.matrix = matrix != AVCOL_SPC_UNSPECIFIED ? matrix : p.height >= 720 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
  p.primaries = primaries != AVCOL_PRI_UNSPECIFIED ? primaries : AVCOL_PRI_BT709;
  p.transfer = transfer != AVCOL_TRC_UNSPECIFIED ? transfer : AVCOL_TRC_BT709;
  p.full = full;
}

class Ffmpeg : public VideoDecoder {
 public:
  Ffmpeg(const AVCodecParameters* p, AVRational tb, const HardwareDecoding* hw) : m_tb(tb) {
    const AVCodec* c = nullptr;
    if (hw) { m_hw = *hw; m_hard = true; }
    if (hw && p->codec_id == AV_CODEC_ID_AV1) c = avcodec_find_decoder_by_name("av1");   // a system's FFmpeg may have dav1d first, which is software
    if (!c) c = avcodec_find_decoder(p->codec_id);
    if (!c) return;
    m_x = avcodec_alloc_context3(c);
    avcodec_parameters_to_context(m_x, p); m_x->pkt_timebase = tb;
    if (m_hard) { m_x->hw_device_ctx = av_buffer_ref(hw->device); m_x->opaque = this; m_x->get_format = choose; m_x->thread_count = 1; }
    else m_x->thread_count = threads();
    if (avcodec_open2(m_x, c, nullptr) < 0) avcodec_free_context(&m_x);
    m_f = av_frame_alloc();
  }
  ~Ffmpeg() override { av_frame_free(&m_f); avcodec_free_context(&m_x); }
  bool open() const { return m_x; }
  bool hardware() const override { return m_hard; }
  Result decode(const AVPacket* p, const Show& show) override {
    int r = avcodec_send_packet(m_x, p);
    if (r == AVERROR(EAGAIN)) { take(show); r = avcodec_send_packet(m_x, p); }
    const bool bad = r < 0;
    failed += bad;
    const bool gone = !take(show);
    if (m_hard && (m_refused || gone || (bad && ++m_bad >= 3))) return UseSoftware;
    if (!bad) m_bad = 0;
    return bad ? Failed : Ok;
  }
  void drain(const Show& show) override { avcodec_send_packet(m_x, nullptr); take(show); }
  void reset() override { avcodec_flush_buffers(m_x); }

 private:
  static AVPixelFormat choose(AVCodecContext* x, const AVPixelFormat* offered) {
    auto* me = static_cast<Ffmpeg*>(x->opaque);
    for (; *offered != AV_PIX_FMT_NONE; offered++) {
      if (*offered != me->m_hw.format) continue;
      av_buffer_unref(&x->hw_frames_ctx);
      if (avcodec_get_hw_frames_parameters(x, x->hw_device_ctx, me->m_hw.format, &x->hw_frames_ctx) < 0) break;
      auto* fc = reinterpret_cast<AVHWFramesContext*>(x->hw_frames_ctx->data);
      if (fc->initial_pool_size) fc->initial_pool_size += kHeld;
      if (av_hwframe_ctx_init(x->hw_frames_ctx) < 0) { av_buffer_unref(&x->hw_frames_ctx); break; }
      return *offered;
    }
    me->m_refused = true;   // not this codec, profile or size: in software then
    return AV_PIX_FMT_NONE;
  }
  bool take(const Show& show) {   // false: a picture is not on the card, as it should be
    while (avcodec_receive_frame(m_x, m_f) >= 0) {
      Picture p; p.pts = m_f->best_effort_timestamp * av_q2d(m_tb); p.width = m_f->width; p.height = m_f->height;
      colours(p, m_f->colorspace, m_f->color_primaries, m_f->color_trc, m_f->color_range == AVCOL_RANGE_JPEG || m_f->format == AV_PIX_FMT_YUVJ420P);
      if (m_hard) {
        if (m_f->format != m_hw.format) return false;
        p.bits = reinterpret_cast<AVHWFramesContext*>(m_f->hw_frames_ctx->data)->sw_format == AV_PIX_FMT_NV12 ? 8 : 10;
        p.texture = m_f->data[0]; p.slice = int(intptr_t(m_f->data[1]));
      } else {
        if (m_f->format == AV_PIX_FMT_YUV420P10) p.bits = 10;
        else if (m_f->format != AV_PIX_FMT_YUV420P && m_f->format != AV_PIX_FMT_YUVJ420P) { failed++; continue; }
        for (int i = 0; i < 3; i++) { p.plane[i] = m_f->data[i]; p.stride[i] = m_f->linesize[i]; }
      }
      p.hold = std::shared_ptr<void>(av_frame_clone(m_f), [](void* f) { auto* x = static_cast<AVFrame*>(f); av_frame_free(&x); });
      if (m_hard && m_hw.format == AV_PIX_FMT_VAAPI) p.texture = p.hold.get();
      decoded++; show(std::move(p));
    }
    return true;
  }
  AVRational m_tb; HardwareDecoding m_hw; AVCodecContext* m_x = nullptr; AVFrame* m_f = nullptr;
  bool m_hard = false, m_refused = false; int m_bad = 0;
};

class Dav1d : public VideoDecoder {
 public:
  explicit Dav1d(AVRational tb) : m_tb(av_q2d(tb)) {
    Dav1dSettings s; dav1d_default_settings(&s); s.n_threads = threads(); s.logger.callback = nullptr;
    if (dav1d_open(&m_c, &s) < 0) m_c = nullptr;
  }
  ~Dav1d() override { if (m_c) dav1d_close(&m_c); }
  bool open() const { return m_c; }
  Result decode(const AVPacket* p, const Show& show) override {
    Dav1dData d = {};
    AVPacket* keep = av_packet_clone(p);   // dav1d reads the packet where it is
    if (!keep) return Failed;
    if (dav1d_data_wrap(&d, keep->data, size_t(keep->size), [](const uint8_t*, void* k) { auto* x = static_cast<AVPacket*>(k); av_packet_free(&x); }, keep) < 0) { av_packet_free(&keep); return Failed; }
    d.m.timestamp = p->pts;
    while (d.sz) {
      const int r = dav1d_send_data(m_c, &d);
      if (r < 0 && r != DAV1D_ERR(EAGAIN)) { dav1d_data_unref(&d); failed++; take(show); return Failed; }
      take(show);
    }
    return Ok;
  }
  void drain(const Show& show) override { take(show); }   // without new data dav1d gives what it holds
  void reset() override { dav1d_flush(m_c); }

 private:
  void take(const Show& show) {
    for (;;) {
      auto* d = new Dav1dPicture{};
      if (dav1d_get_picture(m_c, d) < 0) { delete d; return; }
      Picture p; p.hold = std::shared_ptr<void>(d, [](void* x) { auto* y = static_cast<Dav1dPicture*>(x); dav1d_picture_unref(y); delete y; });
      if (d->p.layout != DAV1D_PIXEL_LAYOUT_I420 || d->p.bpc > 10) { failed++; continue; }
      p.pts = d->m.timestamp * m_tb; p.width = d->p.w; p.height = d->p.h; p.bits = d->p.bpc;
      colours(p, d->seq_hdr->mtrx, d->seq_hdr->pri, d->seq_hdr->trc, d->seq_hdr->color_range);   // the same numbers as FFmpeg's
      for (int i = 0; i < 3; i++) { p.plane[i] = static_cast<const uint8_t*>(d->data[i]); p.stride[i] = d->stride[i ? 1 : 0]; }
      decoded++; show(std::move(p));
    }
  }
  double m_tb; Dav1dContext* m_c = nullptr;
};
}

std::unique_ptr<VideoDecoder> makeVideoDecoder(const AVCodecParameters* p, AVRational tb, const HardwareDecoding* hw, std::string& err) {
  const int id = p->codec_id;
  if (id == AV_CODEC_ID_H264 || id == AV_CODEC_ID_VP9 || id == AV_CODEC_ID_AV1) {
    if (hw && hw->device) { auto d = std::make_unique<Ffmpeg>(p, tb, hw); if (d->open()) return d; }
    if (id == AV_CODEC_ID_AV1) { auto d = std::make_unique<Dav1d>(tb); if (d->open()) return d; }
    else { auto d = std::make_unique<Ffmpeg>(p, tb, nullptr); if (d->open()) return d; }
  }
  err = std::string("video: no decoder for ") + avcodec_get_name(p->codec_id);
  return nullptr;
}
