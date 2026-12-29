// The decoders of the native player: VideoToolbox for VP9 (vp9feed.h), H.264 and, on Macs that have it, AV1; else
// FFmpeg's for VP9 and H.264 and dav1d for AV1. 4:2:0, 8-bit, and 10-bit for HDR (VP9 profile 2, AV1). Each gives its pictures in the order they are shown.
#pragma once
#include <CoreVideo/CoreVideo.h>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#define AVMediaType FFmpegMediaType   // AVFoundation has a type of this name
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}
#undef AVMediaType

class VideoDecoder {
 public:
  using Show = std::function<void(CVPixelBufferRef, double pts)>;
  enum Result { Ok, Failed, UseSoftware };   // UseSoftware: this decoder cannot go on; another from the last picture shown
  struct Counts { int decoded = 0, keptHidden = 0, reshown = 0, failed = 0; };
  virtual ~VideoDecoder() = default;
  virtual bool hardware() const = 0;
  virtual size_t lookahead() const { return 1; }   // packets it wants to see after the one to decode
  virtual Result decode(const AVPacket* p, const std::deque<AVPacket*>& ahead, const Show& show) = 0;
  virtual void drain(const Show& show) = 0;        // no more packets: what is still held
  virtual void reset() = 0;                        // after seeking; the next packet is a key frame
  virtual std::vector<uint8_t> headers() const { return {}; }   // the stream's parameters as they are now, if they can change on the way: for the decoder after this one
  Counts counts;
};
// nullptr: err says why.
std::unique_ptr<VideoDecoder> makeVideoDecoder(const AVCodecParameters* par, AVRational timeBase, bool software, std::string& err);
bool nativeDecodes(int codecId);   // in hardware here
bool nativeDecodesHdr();           // 10-bit VP9 in hardware here
bool isHdr(const AVCodecParameters* par);   // brightness as PQ or HLG

int replayFrozen(const char* file);   // gives the hardware decoder a .frozen file (decoderfreeze.h); 0: it answered every sample
