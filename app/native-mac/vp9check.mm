// vp9check <file.webm> <packets> <all|need> <none|reshow>: every picture that Vp9Feed gets out of VideoToolbox against FFmpeg's
// software decoder, pixel by pixel. reshow: a command showing each hidden frame is added some packets after it, as an encoder would.
#include "vp9feed.h"
#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
#include <unistd.h>
#include <atomic>
#include <string>
#include <thread>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}
static std::atomic<int> beat{0};
static uint64_t mix(uint64_t h, uint8_t b) { return (h ^ b) * 1099511628211ull; }
static uint64_t hashOf(const uint8_t* y, size_t ys, const uint8_t* u, const uint8_t* v, size_t cs, int step, int w, int h) {
  uint64_t x = 1469598103934665603ull;
  for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) x = mix(x, y[j * ys + i]);
  for (int j = 0; j < (h + 1) / 2; j++) for (int i = 0; i < (w + 1) / 2; i++) { x = mix(x, u[j * cs + i * step]); x = mix(x, v[j * cs + i * step]); }
  return x;
}
int main(int argc, char** argv) {
  if (argc < 5) return 2;
  const int max = atoi(argv[2]); const bool reshow = !strcmp(argv[4], "reshow");
  std::thread([] { int last = -1, same = 0; for (;;) { sleep(1); if (beat == last) { if (++same >= 6) { puts("  HANG"); fflush(stdout); _exit(3); } } else same = 0; last = beat; } }).detach();
  AVFormatContext* in = nullptr;
  if (avformat_open_input(&in, argv[1], nullptr, nullptr) < 0) { puts("cannot open"); return 1; }
  avformat_find_stream_info(in, nullptr);
  const AVCodecParameters* par = in->streams[0]->codecpar;
  std::vector<std::vector<uint8_t>> packets; int hidden = 0, intraOnly = 0, commands = 0, inFile = 0;
  { Vp9Feed scan; AVPacket* p = av_packet_alloc(); std::vector<Vp9Frame> fr; int slotAt[8]; std::fill(slotAt, slotAt + 8, -1); int n = 0;
    while (n < max && av_read_frame(in, p) >= 0) {
      if (p->stream_index) { av_packet_unref(p); continue; }
      n++;
      if (!scan.split(p->data, p->size, fr)) { printf("  packet %d cannot be read\n", n); return 1; }
      packets.emplace_back(p->data, p->data + p->size); av_packet_unref(p);
      for (auto& f : fr) {
        if (f.showExisting) { inFile++; continue; }
        for (int i = 0; i < 8; i++) if (f.refresh >> i & 1) slotAt[i] = -1;
        if (!f.visible) { hidden++; intraOnly += f.intraOnly; for (int i = 0; i < 8; i++) if (f.refresh >> i & 1) { slotAt[i] = n; break; } }
      }
      if (reshow) for (int i = 0; i < 8; i++) if (slotAt[i] > 0 && n - slotAt[i] == 3 + (slotAt[i] % 5)) { packets.push_back({uint8_t(0x88 | i)}); slotAt[i] = -1; commands++; }
    } }
  // software
  std::vector<uint64_t> want;
  { const AVCodec* c = avcodec_find_decoder(AV_CODEC_ID_VP9); AVCodecContext* x = avcodec_alloc_context3(c);
    avcodec_parameters_to_context(x, par); x->thread_count = 4; avcodec_open2(x, c, nullptr); AVFrame* f = av_frame_alloc();
    auto drain = [&] { while (avcodec_receive_frame(x, f) >= 0) want.push_back(hashOf(f->data[0], f->linesize[0], f->data[1], f->data[2], f->linesize[1], 1, f->width, f->height)); };
    for (auto& d : packets) { AVPacket* p = av_packet_alloc(); av_new_packet(p, int(d.size())); memcpy(p->data, d.data(), d.size()); avcodec_send_packet(x, p); av_packet_free(&p); drain(); beat++; }
    avcodec_send_packet(x, nullptr); drain(); }
  // VideoToolbox
  VTRegisterSupplementalVideoDecoderIfAvailable(kCMVideoCodecType_VP9);
  const uint8_t vpcc[12] = {1, 0, 0, 0, 0, 41, 8 << 4 | 1 << 1, 1, 1, 1, 0, 0};
  NSDictionary* ext = @{(id)kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms: @{@"vpcC": [NSData dataWithBytes:vpcc length:12]}};
  CMVideoFormatDescriptionRef fd = nullptr; CMVideoFormatDescriptionCreate(nullptr, kCMVideoCodecType_VP9, par->width, par->height, (__bridge CFDictionaryRef)ext, &fd);
  NSDictionary* spec = @{(id)kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder: @YES};
  NSDictionary* attrs = @{(id)kCVPixelBufferIOSurfacePropertiesKey: @{}, (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange)};
  VTDecompressionSessionRef s = nullptr;
  if (OSStatus e = VTDecompressionSessionCreate(nullptr, fd, (__bridge CFDictionaryRef)spec, (__bridge CFDictionaryRef)attrs, nullptr, &s)) { printf("  no hardware decoder: %d\n", int(e)); return 1; }
  Vp9Feed feed; feed.convertAll = !strcmp(argv[3], "all");
  std::deque<std::vector<Vp9Frame>> q; { Vp9Feed parser; for (auto& d : packets) { q.emplace_back(); parser.split(d.data(), d.size(), q.back()); } }
  std::vector<uint64_t> got; uint64_t kept[8] = {}; int failed = 0, lost = 0, sent = 0;
  const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
  while (!q.empty()) {
    const auto packet = std::move(q.front()); q.pop_front();
    const std::deque<std::vector<Vp9Frame>> ahead(q.begin(), q.begin() + std::min<size_t>(q.size(), 40));
    for (auto& st : feed.steps(packet, ahead)) {
      if (st.sample.empty()) { if (!kept[st.slot]) lost++; got.push_back(kept[st.slot]); continue; }
      for (int i = 0; i < 8; i++) if (st.forget >> i & 1) kept[i] = 0;
      CMBlockBufferRef bb = nullptr; CMSampleBufferRef sb = nullptr; const size_t z = st.sample.size();
      CMBlockBufferCreateWithMemoryBlock(nullptr, nullptr, z, nullptr, nullptr, 0, z, kCMBlockBufferAssureMemoryNowFlag, &bb);
      CMBlockBufferReplaceDataBytes(st.sample.data(), bb, 0, z);
      CMSampleBufferCreateReady(nullptr, bb, fd, 1, 0, nullptr, 1, &z, &sb);
      __block uint64_t h = 0; __block OSStatus err = 0; sent++;
      const OSStatus e = VTDecompressionSessionDecodeFrameWithOutputHandler(s, sb, 0, nullptr, ^(OSStatus status, VTDecodeInfoFlags, CVImageBufferRef b, CMTime, CMTime) {
        err = status; if (!b) return;
        CVPixelBufferLockBaseAddress(b, kCVPixelBufferLock_ReadOnly);
        const uint8_t* c = (const uint8_t*)CVPixelBufferGetBaseAddressOfPlane(b, 1);
        h = hashOf((const uint8_t*)CVPixelBufferGetBaseAddressOfPlane(b, 0), CVPixelBufferGetBytesPerRowOfPlane(b, 0), c, c + 1, CVPixelBufferGetBytesPerRowOfPlane(b, 1), 2, int(CVPixelBufferGetWidth(b)), int(CVPixelBufferGetHeight(b)));
        CVPixelBufferUnlockBaseAddress(b, kCVPixelBufferLock_ReadOnly);
      });
      VTDecompressionSessionWaitForAsynchronousFrames(s); beat++;
      CFRelease(sb); CFRelease(bb);
      if (e || err || !h) { if (!failed++) printf("  first failure: sample %d, %d/%d\n", sent, int(e), int(err)); }
      for (int i = 0; i < 8; i++) if (st.store >> i & 1) kept[i] = h;
      if (st.show) got.push_back(h);
    }
  }
  const double secs = CFAbsoluteTimeGetCurrent() - t0;
  int same = 0, first = -1; for (size_t i = 0; i < std::max(want.size(), got.size()); i++) { if (i < want.size() && i < got.size() && want[i] == got[i]) same++; else if (first < 0) first = int(i); }
  printf("  %dx%d: hidden %d (intra-only %d), re-shown %d (+%d in the file), sent as visible %d | software %zu, hardware %zu, identical %d, first different %d, lost %d, failed %d | %.0f/s\n",
         par->width, par->height, hidden, intraOnly, commands, inFile, feed.converted, want.size(), got.size(), same, first, lost, failed, got.size() / secs);
  fflush(stdout); _exit(same == int(want.size()) && want.size() == got.size() ? 0 : 1);
}
