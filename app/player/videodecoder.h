// The decoders of our own player: the graphics card's through FFmpeg where it can, else FFmpeg's for H.264 and VP9 and
// dav1d for AV1, on many threads. 4:2:0, 8 and 10 bits. Each gives its pictures in the order they are shown.
#pragma once
#include <deque>
#include <functional>
#include <memory>
#include <string>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
}

// A decoded picture. Its memory is the decoder's own, shared: nothing is copied until the player uploads it.
struct Picture {
  double pts = 0;
  int width = 0, height = 0, bits = 8;
  int matrix = AVCOL_SPC_BT709, primaries = AVCOL_PRI_BT709, transfer = AVCOL_TRC_BT709; bool full = false;   // full: levels 0 to 255
  double peak = 0;                                             // HDR: how bright it gets, in cd/m2, as the file says; 0: it does not
  bool hdr() const { return transfer == AVCOL_TRC_SMPTE2084 || transfer == AVCOL_TRC_ARIB_STD_B67; }   // brightness as PQ or HLG
  const uint8_t* plane[3] = {}; ptrdiff_t stride[3] = {};      // in memory: Y, U, V
  void* texture = nullptr; int slice = 0;                      // on the card: ID3D11Texture2D*, NV12 or P010; with VA-API the AVFrame*
  std::shared_ptr<void> hold;                                  // keeps either
};

// The card's decoder: an FFmpeg device, and the pixel format its pictures have.
struct HardwareDecoding {
  AVBufferRef* device = nullptr; AVPixelFormat format = AV_PIX_FMT_NONE;
};

class VideoDecoder {
 public:
  using Show = std::function<void(Picture)>;
  enum Result { Ok, Failed, UseSoftware };         // UseSoftware: the card cannot go on; another decoder from the last picture shown
  virtual ~VideoDecoder() = default;
  virtual bool hardware() const { return false; }
  virtual Result decode(const AVPacket* p, const Show& show) = 0;
  virtual void drain(const Show& show) = 0;        // no more packets: what is still held
  virtual void reset() = 0;                        // after seeking; the next packet is a key frame
  int decoded = 0, failed = 0;
};
// hw: null for software only. nullptr: err says why.
std::unique_ptr<VideoDecoder> makeVideoDecoder(const AVCodecParameters* par, AVRational timeBase, const HardwareDecoding* hw, std::string& err);
