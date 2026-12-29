// decodecheck --replay <decoder-….frozen>: gives the hardware decoder again what it froze on (videodecoder.h).
// decodecheck <file> <packets> [every n packets seek]: the hardware decoder of the native player against its software one, picture by picture.
#include "videodecoder.h"
#import <Foundation/Foundation.h>
#include <algorithm>
#include <cmath>
struct Pic { double pts; uint64_t h; };
static uint64_t hashOf(CVPixelBufferRef b) {
  uint64_t x = 1469598103934665603ull; CVPixelBufferLockBaseAddress(b, kCVPixelBufferLock_ReadOnly);
  for (int p = 0; p < 2; p++) {
    const uint8_t* d = (const uint8_t*)CVPixelBufferGetBaseAddressOfPlane(b, p); const size_t s = CVPixelBufferGetBytesPerRowOfPlane(b, p), w = CVPixelBufferGetWidthOfPlane(b, p) * (p + 1) * (CVPixelBufferGetPixelFormatType(b) == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange ? 2 : 1);
    for (size_t j = 0; j < CVPixelBufferGetHeightOfPlane(b, p); j++) for (size_t i = 0; i < w; i++) x = (x ^ d[j * s + i]) * 1099511628211ull;
  }
  CVPixelBufferUnlockBaseAddress(b, kCVPixelBufferLock_ReadOnly); return x;
}
static std::vector<Pic> run(const char* file, size_t max, int seekEvery, bool software, bool& hw, double& fps, int& failed) {
  std::vector<Pic> out; AVFormatContext* ic = nullptr;
  if (avformat_open_input(&ic, file, nullptr, nullptr) < 0 || avformat_find_stream_info(ic, nullptr) < 0) return out;
  for (unsigned i = 1; i < ic->nb_streams; i++) ic->streams[i]->discard = AVDISCARD_ALL;   // the picture is the first
  if (seekEvery) {   // the whole file's key frames known first: else a seek lands where this decoder happened to have read to
    AVPacket* p = av_packet_alloc(); while (av_read_frame(ic, p) >= 0) av_packet_unref(p);
    av_packet_free(&p); av_seek_frame(ic, -1, 0, AVSEEK_FLAG_BACKWARD);
  }
  std::string err; auto d = makeVideoDecoder(ic->streams[0]->codecpar, ic->streams[0]->time_base, software, err);
  if (!d) { printf("  %s\n", err.c_str()); return out; }
  hw = d->hardware(); d->reset(); bool first = true;
  std::deque<AVPacket*> q; size_t n = 0; bool end = false, key = true; int jump = 0; double spent = 0;
  const VideoDecoder::Show show = [&](CVPixelBufferRef b, double t) { const double t0 = CFAbsoluteTimeGetCurrent();
    if (first) {
      first = false; const OSType f = CVPixelBufferGetPixelFormatType(b);
      auto has = [&](CFStringRef k) { id v = (__bridge_transfer id)CVBufferCopyAttachment(b, k, nullptr); return v ? [[v description] UTF8String] : "-"; };
      printf("  %s gives %c%c%c%c, %s; %s; mastering %s; light %s\n", software ? "software" : "first choice", char(f >> 24), char(f >> 16), char(f >> 8), char(f), has(kCVImageBufferTransferFunctionKey), has(kCVImageBufferColorPrimariesKey), has(kCVImageBufferMasteringDisplayColorVolumeKey), has(kCVImageBufferContentLightLevelInfoKey));
    }
    out.push_back({t, hashOf(b)}); spent += CFAbsoluteTimeGetCurrent() - t0; };
  const double t0 = CFAbsoluteTimeGetCurrent();
  for (;;) @autoreleasepool {
    while (!end && q.size() <= d->lookahead()) { AVPacket* p = av_packet_alloc(); int r; while ((r = av_read_frame(ic, p)) >= 0 && p->stream_index) av_packet_unref(p); if (r < 0) { av_packet_free(&p); end = true; } else q.push_back(p); }
    if (q.empty() || n++ == max) break;
    AVPacket* p = q.front(); q.pop_front();
    if (!key || p->flags & AV_PKT_FLAG_KEY) { key = false; d->decode(p, q, show); }
    av_packet_free(&p);
    if (seekEvery && n / size_t(seekEvery) > size_t(jump)) { static const double at[] = {5, 0, 2, 7, 3}; for (auto*& x : q) av_packet_free(&x); q.clear(); d->drain(show); d->reset(); end = false; key = true; av_seek_frame(ic, -1, int64_t(at[jump++ % 5] * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD); }
  }
  for (auto*& x : q) av_packet_free(&x);
  d->drain(show); fps = out.size() / (CFAbsoluteTimeGetCurrent() - t0 - spent); failed = d->counts.failed; avformat_close_input(&ic); return out;
}
int main(int c, char** v) {
  if (c == 3 && !strcmp(v[1], "--replay")) return replayFrozen(v[2]);
  av_log_set_level(AV_LOG_FATAL); bool h = false, s = false; double fh = 0, fs = 0; int bh = 0, bs = 0; const size_t max = size_t(atoi(v[2])); const int seek = c > 3 ? atoi(v[3]) : 0;
  const auto a = run(v[1], max, seek, false, h, fh, bh), b = run(v[1], max, seek, true, s, fs, bs);
  size_t same = 0, order = 0; for (size_t i = 0; i < std::min(a.size(), b.size()); i++) same += a[i].h == b[i].h && std::fabs(a[i].pts - b[i].pts) < 1e-6;
  if (getenv("DIFFS")) for (size_t i = 0, k = 0; i < std::min(a.size(), b.size()); i++) if (a[i].h != b[i].h || a[i].pts != b[i].pts) { printf("  %zu: %.3f / %.3f %s\n", i, a[i].pts, b[i].pts, a[i].h == b[i].h ? "same picture" : "different"); if (++k == 6) break; }
  if (!seek) for (size_t i = 1; i < a.size(); i++) order += a[i].pts <= a[i - 1].pts;
  printf("  first choice: %s, %zu pictures, %.0f/s, failed %d | software: %zu, %.0f/s, failed %d | identical %zu, out of order %zu\n", h ? "hardware" : "software", a.size(), fh, bh, b.size(), fs, bs, same, order);
  return a.empty() || same != a.size() || a.size() != b.size() || order;
}
