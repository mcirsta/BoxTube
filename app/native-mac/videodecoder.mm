#include "videodecoder.h"
#include "decoderfreeze.h"
#include "vp9feed.h"
#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
#include <dav1d/dav1d.h>
#include <sys/sysctl.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <thread>
#include <vector>
extern "C" {
#include <libavutil/mastering_display_metadata.h>
}

namespace {
double clockNow() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }

// 10 bits a sample: VP9 says so with its profile, AV1 in its configuration (av1C, third byte).
bool tenBit(const AVCodecParameters* p) {
  if (p->codec_id == AV_CODEC_ID_VP9) return p->profile == 2;
  return p->codec_id == AV_CODEC_ID_AV1 && p->extradata_size > 3 && p->extradata[0] == 0x81 && (p->extradata[2] & 0x60) == 0x40;
}

struct Colour {
  int pri = 1, trc = 1, mat = 1; bool full = false, ten = false;   // unknown: BT.709
  NSData *mastering = nil, *light = nil;   // HDR: the screen it was made on, and how bright it gets, as in an HEVC SEI message
  explicit Colour(const AVCodecParameters* p) {
    auto known = [](int v) { return v > 0 && v != 2; };
    if (known(p->color_primaries)) pri = p->color_primaries;
    if (known(p->color_trc)) trc = p->color_trc;
    if (known(p->color_space)) mat = p->color_space;
    full = p->color_range == AVCOL_RANGE_JPEG; ten = tenBit(p);
    if (!isHdr(p)) return;   // (YouTube leaves some of this on the usual versions too)
    auto side = [p](AVPacketSideDataType t, size_t n) -> const void* { const AVPacketSideData* s = av_packet_side_data_get(p->coded_side_data, p->nb_coded_side_data, t); return s && s->size >= n ? s->data : nullptr; };
    auto put = [](NSMutableData* d, double v, int bytes) { const uint32_t x = uint32_t(std::clamp(v, 0.0, bytes == 2 ? 65535.0 : 4294967295.0)); for (int i = bytes - 1; i >= 0; i--) { const uint8_t b = uint8_t(x >> (8 * i)); [d appendBytes:&b length:1]; } };
    if (auto* m = (const AVMasteringDisplayMetadata*)side(AV_PKT_DATA_MASTERING_DISPLAY_METADATA, sizeof(AVMasteringDisplayMetadata)); m && m->has_primaries && m->has_luminance) {
      NSMutableData* d = [NSMutableData data];
      for (int c : {1, 2, 0}) for (int i = 0; i < 2; i++) put(d, av_q2d(m->display_primaries[c][i]) * 50000 + 0.5, 2);   // green, blue, red
      for (int i = 0; i < 2; i++) put(d, av_q2d(m->white_point[i]) * 50000 + 0.5, 2);
      put(d, av_q2d(m->max_luminance) * 10000 + 0.5, 4); put(d, av_q2d(m->min_luminance) * 10000 + 0.5, 4);
      mastering = d;
    }
    if (auto* l = (const AVContentLightMetadata*)side(AV_PKT_DATA_CONTENT_LIGHT_LEVEL, sizeof(AVContentLightMetadata)); l && l->MaxCLL) { NSMutableData* d = [NSMutableData data]; put(d, l->MaxCLL, 2); put(d, l->MaxFALL, 2); light = d; }
  }
  OSType pixels() const {
    if (ten) return full ? kCVPixelFormatType_420YpCbCr10BiPlanarFullRange : kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange;
    return full ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
  }
  void tag(void (^with)(CFStringRef key, CFTypeRef value)) const {
    if (CFStringRef s = CVColorPrimariesGetStringForIntegerCodePoint(pri)) with(kCVImageBufferColorPrimariesKey, s);
    if (CFStringRef s = CVTransferFunctionGetStringForIntegerCodePoint(trc)) with(kCVImageBufferTransferFunctionKey, s);
    if (CFStringRef s = CVYCbCrMatrixGetStringForIntegerCodePoint(mat)) with(kCVImageBufferYCbCrMatrixKey, s);
    if (mastering) with(kCVImageBufferMasteringDisplayColorVolumeKey, (__bridge CFTypeRef)mastering);
    if (light) with(kCVImageBufferContentLightLevelInfoKey, (__bridge CFTypeRef)light);
  }
};

// ---- VideoToolbox

class Session {
 public:
  Session(const AVCodecParameters* p, CMVideoCodecType type, NSString* atom, NSData* config) : m_colour(p), m_config(config) {
    char b[160]; snprintf(b, sizeof b, "%s %d %d %d %d %d %d %d", avcodec_get_name(p->codec_id), p->width, p->height, m_colour.ten, m_colour.full, m_colour.pri, m_colour.trc, m_colour.mat); m_what = b;
    NSMutableDictionary* ext = [@{(id)kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms: @{atom: config}, (id)kCMFormatDescriptionExtension_FullRangeVideo: @(m_colour.full)} mutableCopy];
    m_colour.tag(^(CFStringRef k, CFTypeRef v) { ext[(__bridge id)k] = (__bridge id)v; });   // the format's keys have the same names
    if (m_colour.ten) ext[(id)kCMFormatDescriptionExtension_BitsPerComponent] = @10;
    if (type == kCMVideoCodecType_VP9) VTRegisterSupplementalVideoDecoderIfAvailable(type);
    CMVideoFormatDescriptionCreate(nullptr, type, p->width, p->height, (__bridge CFDictionaryRef)ext, &m_format);
  }
  ~Session() { close(); forget(); if (m_format) CFRelease(m_format); }
  bool open() {
    close();
    if (!m_format) return false;
    NSDictionary* spec = @{(id)kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder: @YES};
    NSDictionary* attrs = @{(id)kCVPixelBufferIOSurfacePropertiesKey: @{}, (id)kCVPixelBufferMetalCompatibilityKey: @YES, (id)kCVPixelBufferPixelFormatTypeKey: @(m_colour.pixels())};
    const OSStatus st = VTDecompressionSessionCreate(nullptr, m_format, (__bridge CFDictionaryRef)spec, (__bridge CFDictionaryRef)attrs, nullptr, &m_session);
    if (st) nativeSay("decoder: no session for %s (error %d)", m_what.c_str(), int(st));
    m_opened = clockNow(); m_given = 0; m_slowest = 0;
    return st == noErr;
  }
  static constexpr OSStatus kNoAnswer = -1;
  // One picture for one sample; the caller releases it. nullptr on failure, and when the system's decoder does not answer
  // (seen once: it said nothing for 20 s). The session is left behind then, and ends when it does answer.
  CVPixelBufferRef decode(const uint8_t* data, size_t n, bool key, OSStatus& status) {
    if (!m_session) { status = kVTInvalidSessionErr; return nullptr; }
    CMBlockBufferRef bb = nullptr; CMSampleBufferRef sb = nullptr;
    status = CMBlockBufferCreateWithMemoryBlock(nullptr, nullptr, n, nullptr, nullptr, 0, n, kCMBlockBufferAssureMemoryNowFlag, &bb);
    if (status) return nullptr;
    CMBlockBufferReplaceDataBytes(data, bb, 0, n);
    status = CMSampleBufferCreateReady(nullptr, bb, m_format, 1, 0, nullptr, 1, &n, &sb);
    if (key) forget();
    if (m_sinceBytes + n <= kMostKept) { m_since.push_back(bb); m_sinceBytes += n; } else { CFRelease(bb); m_whole = false; }   // (the memory is the sample's own)
    if (status) return nullptr;
    struct Answer {
      std::atomic<bool> late{false};
      CVPixelBufferRef out = nullptr; OSStatus call = noErr, picture = noErr; dispatch_semaphore_t done = dispatch_semaphore_create(0);
      ~Answer() { if (out) CVPixelBufferRelease(out); }
    };
    const auto a = std::make_shared<Answer>();
    const VTDecompressionSessionRef session = m_session;   // its reference stays until the queue is through (close and abandon end it there)
    static const int hangAt = getenv("BOXTUBE_TEST_DECODER_HANGS") ? atoi(getenv("BOXTUBE_TEST_DECODER_HANGS")) : 0;   // test hook: no answer to this frame for 20 s
    const bool hang = hangAt && ++m_asked == hangAt;
    const double asked = clockNow(); m_given++;
    dispatch_async(m_queue, ^{
      if (hang) sleep(20);
      a->call = VTDecompressionSessionDecodeFrameWithOutputHandler(session, sb, 0, nullptr, ^(OSStatus st, VTDecodeInfoFlags, CVImageBufferRef b, CMTime, CMTime) { a->picture = st; if (b && !a->out) a->out = CVPixelBufferRetain(b); });
      if (!a->call) VTDecompressionSessionWaitForAsynchronousFrames(session);
      CFRelease(sb);
      if (a->late) nativeSay("decoder: the frozen one answered after %.1f s (call %d, picture %d, %s)", clockNow() - asked, int(a->call), int(a->picture), a->out ? "with a picture" : "without one");
      dispatch_semaphore_signal(a->done);
    });
    if (dispatch_semaphore_wait(a->done, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC))) { a->late = true; frozen(data, n, key); abandon(); status = kNoAnswer; return nullptr; }
    const double took = clockNow() - asked; m_slowest = std::max(m_slowest, took); m_answered = clockNow();
    if (took > 0.5) nativeSay("decoder: slow, %.2f s for sample %d (%zu bytes) of %s", took, m_given, n, m_what.c_str());
    CVPixelBufferRef out = a->out; a->out = nullptr;
    status = a->call;
    if (!status && !out) status = a->picture ? a->picture : kVTVideoDecoderBadDataErr;
    if (!out) nativeSay("decoder: no picture for sample %d (%zu bytes%s) of %s: call %d, picture %d", m_given, n, key ? ", key frame" : "", m_what.c_str(), int(a->call), int(a->picture));
    return out;
  }
  static bool gone(OSStatus s) { return s == kVTInvalidSessionErr || s == kVTVideoDecoderMalfunctionErr; }   // e.g. after sleep: a new session helps
 private:
  void abandon() {
    const VTDecompressionSessionRef s = m_session; m_session = nullptr;
    dispatch_async(m_queue, ^{ VTDecompressionSessionInvalidate(s); CFRelease(s); });
    m_queue = dispatch_queue_create("boxtube.decode", DISPATCH_QUEUE_SERIAL);
  }
  void forget() { for (auto b : m_since) CFRelease(b); m_since.clear(); m_sinceBytes = 0; m_whole = true; }
  // The decoder does not answer: all that may tell why goes to the log (and decoderfreeze.h).
  void frozen(const uint8_t* data, size_t n, bool key) {
    char start[49] = ""; for (size_t i = 0; i < std::min<size_t>(n, 16); i++) snprintf(start + 3 * i, 4, "%02x ", data[i]);
    timeval woke = {}; size_t w = sizeof woke; sysctlbyname("kern.waketime", &woke, &w, nullptr, 0);
    int pressure = 0; w = sizeof pressure; sysctlbyname("kern.memorystatus_vm_pressure_level", &pressure, &w, nullptr, 0);
    const double t = clockNow();
    nativeSay("decoder: FROZEN, no answer for 2 s. %s (codec, width, height, 10-bit, full range, primaries, transfer, matrix); sample %d of the session, %zu bytes, %s, starts %s", m_what.c_str(), m_given, n, key ? "a key frame" : "not a key frame", start);
    nativeSay("decoder: session open for %.1f s, slowest answer before %.3f s, last one %.1f s ago; heat %d of 3, memory pressure %d (1 normal, 2, 4); %s", t - m_opened, m_slowest, m_answered > 0 ? t - m_answered : -1, int(NSProcessInfo.processInfo.thermalState), pressure,
              woke.tv_sec ? [NSString stringWithFormat:@"woke from sleep %.0f s ago", NSDate.date.timeIntervalSince1970 - woke.tv_sec].UTF8String : "no sleep since the start");
    decoderFroze("BoxTube frozen decoder 1\n" + m_what + " " + std::to_string(m_since.size()) + " " + (m_whole ? "whole" : "cut") + "\n", (__bridge CFDataRef)m_config, m_since);
  }
  void close() { if (m_session) { VTDecompressionSessionInvalidate(m_session); CFRelease(m_session); m_session = nullptr; } }
  Colour m_colour;
  CMVideoFormatDescriptionRef m_format = nullptr;
  VTDecompressionSessionRef m_session = nullptr;
  dispatch_queue_t m_queue = dispatch_queue_create("boxtube.decode", DISPATCH_QUEUE_SERIAL);
  int m_asked = 0;
  // For the log, should it freeze
  static constexpr size_t kMostKept = 64 << 20;
  NSData* m_config; std::string m_what;
  std::vector<CMBlockBufferRef> m_since; size_t m_sinceBytes = 0; bool m_whole = false;   // given since the last key frame
  int m_given = 0; double m_opened = 0, m_slowest = 0, m_answered = 0;
};

// What both hardware decoders do when a frame fails: no answer, three in a row, or a lost session that cannot be opened again, is the end.
struct Trouble {
  int inRow = 0;
  VideoDecoder::Result failed(Session& s, OSStatus status) {
    if (++inRow >= 3 || status == Session::kNoAnswer || (Session::gone(status) && !s.open())) return VideoDecoder::UseSoftware;
    return VideoDecoder::Failed;
  }
};

class Vp9Hardware : public VideoDecoder {
 public:
  Vp9Hardware(const AVCodecParameters* p, AVRational tb) : m_tb(av_q2d(tb)), m_session(p, kCMVideoCodecType_VP9, @"vpcC", config(p)) {}
  ~Vp9Hardware() override { reset(); }
  bool open() { return m_session.open(); }
  bool hardware() const override { return true; }
  size_t lookahead() const override { return 40; }
  Result decode(const AVPacket* p, const std::deque<AVPacket*>& ahead, const Show& show) override {
    for (size_t i = m_parsed.size(); i <= ahead.size() && i <= lookahead(); i++) {
      const AVPacket* q = i ? ahead[i - 1] : p;
      std::vector<Vp9Frame> f;
      if (!m_parser.split(q->data, size_t(q->size), f)) f.clear();
      m_parsed.push_back(std::move(f));
    }
    const auto frames = std::move(m_parsed.front()); m_parsed.pop_front();
    if (frames.empty()) { counts.failed++; return Failed; }
    Result result = Ok; bool key = p->flags & AV_PKT_FLAG_KEY;
    for (auto& st : m_feed.steps(frames, m_parsed)) {
      if (st.sample.empty()) {
        counts.reshown++;
        if (!m_kept[st.slot]) return UseSoftware;   // its picture never came out (an intra-only hidden frame)
        show(m_kept[st.slot], p->pts * m_tb);
        continue;
      }
      for (int i = 0; i < 8; i++) if (st.forget >> i & 1) keep(i, nullptr);
      OSStatus status = noErr;
      CVPixelBufferRef out = m_session.decode(st.sample.data(), st.sample.size(), key, status);
      key = false;
      for (int i = 0; i < 8; i++) if (st.store >> i & 1) keep(i, out);
      if (!out) { counts.failed++; if ((result = m_trouble.failed(m_session, status)) == UseSoftware) return result; continue; }
      m_trouble.inRow = 0; counts.decoded++;
      if (st.show) show(out, p->pts * m_tb);
      CVPixelBufferRelease(out);
    }
    counts.keptHidden = m_feed.converted;
    return result;
  }
  void drain(const Show&) override {}
  void reset() override { m_parsed.clear(); m_feed.reset(); for (int i = 0; i < 8; i++) keep(i, nullptr); }
 private:
  static NSData* config(const AVCodecParameters* p) {
    const Colour c(p);
    const uint8_t v[12] = {1, 0, 0, 0, uint8_t(c.ten ? 2 : 0), 51, uint8_t((c.ten ? 10 : 8) << 4 | 1 << 1 | c.full), uint8_t(c.pri), uint8_t(c.trc), uint8_t(c.mat), 0, 0};
    return [NSData dataWithBytes:v length:12];
  }
  void keep(int i, CVPixelBufferRef b) { if (b) CVPixelBufferRetain(b); if (m_kept[i]) CVPixelBufferRelease(m_kept[i]); m_kept[i] = b; }
  double m_tb; Session m_session; Trouble m_trouble;
  Vp9Feed m_parser, m_feed;
  std::deque<std::vector<Vp9Frame>> m_parsed;   // this packet and those ahead
  CVPixelBufferRef m_kept[8] = {};
};

// H.264 and AV1: a picture per packet, in decoding order; put into showing order here.
class PlainHardware : public VideoDecoder {
 public:
  PlainHardware(const AVCodecParameters* p, AVRational tb, CMVideoCodecType type, NSString* atom)
    : m_tb(av_q2d(tb)), m_session(p, type, atom, [NSData dataWithBytes:p->extradata length:size_t(p->extradata_size)]) {}
  ~PlainHardware() override { reset(); }
  bool open() { return m_session.open(); }
  bool hardware() const override { return true; }
  Result decode(const AVPacket* p, const std::deque<AVPacket*>& ahead, const Show& show) override {
    OSStatus status = noErr; Result result = Ok;
    if (CVPixelBufferRef out = m_session.decode(p->data, size_t(p->size), p->flags & AV_PKT_FLAG_KEY, status)) {
      m_trouble.inRow = 0; counts.decoded++;
      auto at = m_held.emplace(p->pts, out); (void)at;
    } else { counts.failed++; result = m_trouble.failed(m_session, status); if (result == UseSoftware) return result; }
    // No later frame is shown before its own decoding time.
    if (!ahead.empty()) release(show, ahead.front()->dts == AV_NOPTS_VALUE ? p->pts : ahead.front()->dts);
    return result;
  }
  void drain(const Show& show) override { release(show, INT64_MAX); }
  void reset() override { for (auto& h : m_held) CVPixelBufferRelease(h.second); m_held.clear(); }
 private:
  void release(const Show& show, int64_t until) {
    while (!m_held.empty() && m_held.begin()->first <= until) { auto h = m_held.begin(); show(h->second, h->first * m_tb); CVPixelBufferRelease(h->second); m_held.erase(h); }
  }
  double m_tb; Session m_session; Trouble m_trouble;
  std::multimap<int64_t, CVPixelBufferRef> m_held;
};

// H.264 as broadcasts have it (Annex B: start codes, the parameters inside the stream): put into the form VideoToolbox takes,
// with a new session whenever the parameters change.
class StreamHardware : public VideoDecoder {
 public:
  StreamHardware(const AVCodecParameters* p, AVRational tb) : m_par(avcodec_parameters_alloc()), m_timeBase(tb) { avcodec_parameters_copy(m_par, p); std::vector<uint8_t> none; rewrite(p->extradata, size_t(p->extradata_size), none); }
  ~StreamHardware() override { m_in.reset(); avcodec_parameters_free(&m_par); }
  bool open() { return m_sps.empty() || m_pps.empty() || renew(); }   // without parameters yet: at the first key frame
  bool hardware() const override { return true; }
  Result decode(const AVPacket* p, const std::deque<AVPacket*>& ahead, const Show& show) override {
    std::vector<uint8_t> data; data.reserve(size_t(p->size) + 16);
    rewrite(p->data, size_t(p->size), data);
    if (m_new) {
      if (m_in) { m_in->drain(show); add(m_in->counts); }
      if (m_sps.empty() || m_pps.empty()) { counts.failed++; return Failed; }
      if (!renew()) return UseSoftware;
    }
    if (data.empty() || !m_in) return Ok;
    AVPacket q = *p; q.data = data.data(); q.size = int(data.size());
    const Result r = m_in->decode(&q, ahead, show);
    counts = m_before; counts.decoded += m_in->counts.decoded; counts.failed += m_in->counts.failed;
    return r;
  }
  void drain(const Show& show) override { if (m_in) m_in->drain(show); }
  void reset() override { if (m_in) m_in->reset(); }
  std::vector<uint8_t> headers() const override {
    std::vector<uint8_t> h; if (m_sps.empty() || m_pps.empty()) return h;
    for (const auto* set : {&m_sps, &m_pps}) { h.insert(h.end(), {0, 0, 0, 1}); h.insert(h.end(), set->begin(), set->end()); }
    return h;
  }
 private:
  void add(const Counts& c) { m_before.decoded += c.decoded; m_before.failed += c.failed; }
  bool renew() {
    m_new = false;
    std::vector<uint8_t> c = {1, m_sps[1], m_sps[2], m_sps[3], 0xff, 0xe1, uint8_t(m_sps.size() >> 8), uint8_t(m_sps.size())};   // avcC: lengths of 4 bytes, one of each
    c.insert(c.end(), m_sps.begin(), m_sps.end()); c.insert(c.end(), {1, uint8_t(m_pps.size() >> 8), uint8_t(m_pps.size())}); c.insert(c.end(), m_pps.begin(), m_pps.end());
    AVCodecParameters* p = avcodec_parameters_alloc(); avcodec_parameters_copy(p, m_par); size(p);
    av_freep(&p->extradata); p->extradata = (uint8_t*)av_mallocz(c.size() + AV_INPUT_BUFFER_PADDING_SIZE); memcpy(p->extradata, c.data(), c.size()); p->extradata_size = int(c.size());
    m_in = std::make_unique<PlainHardware>(p, m_timeBase, kCMVideoCodecType_H264, @"avcC");
    avcodec_parameters_free(&p);
    return m_in->open();
  }
  void size(AVCodecParameters* p) {   // the picture's size, from the parameters themselves
    const uint8_t* sets[2] = {m_sps.data(), m_pps.data()}; const size_t n[2] = {m_sps.size(), m_pps.size()}; CMFormatDescriptionRef f = nullptr;
    if (CMVideoFormatDescriptionCreateFromH264ParameterSets(nullptr, 2, sets, n, 4, &f) != noErr) return;
    const CMVideoDimensions d = CMVideoFormatDescriptionGetDimensions(f); p->width = d.width; p->height = d.height; CFRelease(f);
  }
  // Takes the parameters out; the rest goes to `out` with lengths in place of start codes.
  void rewrite(const uint8_t* d, size_t n, std::vector<uint8_t>& out) {
    auto next = [&](size_t i) { for (; i + 3 <= n; i++) if (!d[i] && !d[i + 1] && d[i + 2] == 1) return i; return n; };
    for (size_t at = next(0); at < n;) {
      const size_t from = at + 3; at = next(from);
      size_t to = at; while (to > from && !d[to - 1]) to--;   // zeros before a start code belong to it
      if (to <= from) continue;
      const int type = d[from] & 31; const size_t len = to - from;
      if (type == 7 && len > 3) keep(m_sps, d + from, len);
      else if (type == 8) keep(m_pps, d + from, len);
      else if (type != 9 && type < 13) { out.insert(out.end(), {uint8_t(len >> 24), uint8_t(len >> 16), uint8_t(len >> 8), uint8_t(len)}); out.insert(out.end(), d + from, d + to); }
    }
  }
  void keep(std::vector<uint8_t>& set, const uint8_t* d, size_t n) { if (set.size() != n || memcmp(set.data(), d, n)) { set.assign(d, d + n); m_new = true; } }
  AVCodecParameters* m_par; AVRational m_timeBase; std::unique_ptr<PlainHardware> m_in;
  std::vector<uint8_t> m_sps, m_pps; bool m_new = false; Counts m_before;
};

// ---- Software: planar pictures into the kind the display takes

class Pictures {
 public:
  explicit Pictures(const AVCodecParameters* p) : m_colour(p) {}
  ~Pictures() { if (m_pool) CFRelease(m_pool); }
  bool ten() const { return m_colour.ten; }
  // The planes: a byte a sample, or (ten) two with the value in the low bits, which the display wants in the high ones.
  CVPixelBufferRef make(const uint8_t* const planes[3], const ptrdiff_t strides[3], int w, int h) {
    if (!m_pool || w != m_w || h != m_h) {
      if (m_pool) CFRelease(m_pool);
      m_pool = nullptr; m_w = w; m_h = h;
      NSDictionary* a = @{(id)kCVPixelBufferIOSurfacePropertiesKey: @{}, (id)kCVPixelBufferMetalCompatibilityKey: @YES, (id)kCVPixelBufferWidthKey: @(w), (id)kCVPixelBufferHeightKey: @(h),
                          (id)kCVPixelBufferPixelFormatTypeKey: @(m_colour.pixels())};
      CVPixelBufferPoolCreate(nullptr, nullptr, (__bridge CFDictionaryRef)a, &m_pool);
    }
    CVPixelBufferRef b = nullptr;
    if (!m_pool || CVPixelBufferPoolCreatePixelBuffer(nullptr, m_pool, &b)) return nullptr;
    m_colour.tag(^(CFStringRef k, CFTypeRef v) { CVBufferSetAttachment(b, k, v, kCVAttachmentMode_ShouldPropagate); });
    CVPixelBufferLockBaseAddress(b, 0);
    uint8_t* y = (uint8_t*)CVPixelBufferGetBaseAddressOfPlane(b, 0); const size_t ys = CVPixelBufferGetBytesPerRowOfPlane(b, 0);
    if (m_colour.ten) for (int j = 0; j < h; j++) {
      const uint16_t* __restrict i16 = (const uint16_t*)(planes[0] + j * strides[0]); uint16_t* __restrict o = (uint16_t*)(y + j * ys);
      for (int i = 0; i < w; i++) o[i] = uint16_t(i16[i] << 6);
    }
    else for (int j = 0; j < h; j++) memcpy(y + j * ys, planes[0] + j * strides[0], size_t(w));
    uint8_t* c = (uint8_t*)CVPixelBufferGetBaseAddressOfPlane(b, 1); const size_t cs = CVPixelBufferGetBytesPerRowOfPlane(b, 1);
    if (m_colour.ten) for (int j = 0; j < (h + 1) / 2; j++) {
      const uint16_t *__restrict u = (const uint16_t*)(planes[1] + j * strides[1]), *__restrict v = (const uint16_t*)(planes[2] + j * strides[2]); uint16_t* __restrict o = (uint16_t*)(c + j * cs);
      for (int i = 0; i < (w + 1) / 2; i++) { o[2 * i] = uint16_t(u[i] << 6); o[2 * i + 1] = uint16_t(v[i] << 6); }
    }
    else for (int j = 0; j < (h + 1) / 2; j++) {
      const uint8_t *__restrict u = planes[1] + j * strides[1], *__restrict v = planes[2] + j * strides[2]; uint8_t* __restrict o = c + j * cs;
      for (int i = 0; i < (w + 1) / 2; i++) { o[2 * i] = u[i]; o[2 * i + 1] = v[i]; }
    }
    CVPixelBufferUnlockBaseAddress(b, 0);
    return b;
  }
 private:
  Colour m_colour; CVPixelBufferPoolRef m_pool = nullptr; int m_w = 0, m_h = 0;
};
int threads() { return int(std::clamp(std::thread::hardware_concurrency(), 2u, 8u)); }

class FfmpegSoftware : public VideoDecoder {
 public:
  FfmpegSoftware(const AVCodecParameters* p, AVRational tb) : m_tb(tb), m_pictures(p) {
    const AVCodec* c = avcodec_find_decoder(p->codec_id);
    if (!c) return;
    m_x = avcodec_alloc_context3(c);
    avcodec_parameters_to_context(m_x, p); m_x->pkt_timebase = tb; m_x->thread_count = threads();
    if (avcodec_open2(m_x, c, nullptr) < 0) avcodec_free_context(&m_x);
    m_f = av_frame_alloc();
  }
  ~FfmpegSoftware() override { av_frame_free(&m_f); avcodec_free_context(&m_x); }
  bool open() const { return m_x; }
  bool hardware() const override { return false; }
  Result decode(const AVPacket* p, const std::deque<AVPacket*>&, const Show& show) override {
    const bool bad = avcodec_send_packet(m_x, p) < 0;
    counts.failed += bad; take(show);
    return bad ? Failed : Ok;
  }
  void drain(const Show& show) override { avcodec_send_packet(m_x, nullptr); take(show); }
  void reset() override { avcodec_flush_buffers(m_x); }
 private:
  void take(const Show& show) {
    while (avcodec_receive_frame(m_x, m_f) >= 0) {
      if (m_pictures.ten() ? m_f->format != AV_PIX_FMT_YUV420P10 : m_f->format != AV_PIX_FMT_YUV420P && m_f->format != AV_PIX_FMT_YUVJ420P) { counts.failed++; continue; }
      const ptrdiff_t s[3] = {m_f->linesize[0], m_f->linesize[1], m_f->linesize[2]};
      if (CVPixelBufferRef b = m_pictures.make(m_f->data, s, m_f->width, m_f->height)) { counts.decoded++; show(b, m_f->best_effort_timestamp * av_q2d(m_tb)); CVPixelBufferRelease(b); }
    }
  }
  AVRational m_tb; Pictures m_pictures; AVCodecContext* m_x = nullptr; AVFrame* m_f = nullptr;
};

class Av1Software : public VideoDecoder {
 public:
  Av1Software(const AVCodecParameters* p, AVRational tb) : m_tb(av_q2d(tb)), m_pictures(p) {
    Dav1dSettings s; dav1d_default_settings(&s); s.n_threads = threads();
    s.logger.callback = nullptr;
    if (dav1d_open(&m_c, &s) < 0) m_c = nullptr;
  }
  ~Av1Software() override { if (m_c) dav1d_close(&m_c); }
  bool open() const { return m_c; }
  bool hardware() const override { return false; }
  Result decode(const AVPacket* p, const std::deque<AVPacket*>&, const Show& show) override {
    Dav1dData d = {};
    uint8_t* to = dav1d_data_create(&d, size_t(p->size));
    if (!to) return Failed;
    memcpy(to, p->data, size_t(p->size)); d.m.timestamp = p->pts;
    while (d.sz) {
      const int r = dav1d_send_data(m_c, &d);
      if (r < 0 && r != DAV1D_ERR(EAGAIN)) { dav1d_data_unref(&d); counts.failed++; take(show); return Failed; }
      take(show);
    }
    return Ok;
  }
  void drain(const Show& show) override { take(show); }   // without new data dav1d gives what it holds
  void reset() override { dav1d_flush(m_c); }
 private:
  void take(const Show& show) {
    for (;;) {
      Dav1dPicture p = {};
      if (dav1d_get_picture(m_c, &p) < 0) return;
      const uint8_t* planes[3] = {(uint8_t*)p.data[0], (uint8_t*)p.data[1], (uint8_t*)p.data[2]}; const ptrdiff_t s[3] = {p.stride[0], p.stride[1], p.stride[1]};
      if (p.p.bpc != (m_pictures.ten() ? 10 : 8) || p.p.layout != DAV1D_PIXEL_LAYOUT_I420) counts.failed++;
      else if (CVPixelBufferRef b = m_pictures.make(planes, s, p.p.w, p.p.h)) { counts.decoded++; show(b, p.m.timestamp * m_tb); CVPixelBufferRelease(b); }
      dav1d_picture_unref(&p);
    }
  }
  double m_tb; Pictures m_pictures; Dav1dContext* m_c = nullptr;
};
}

bool nativeDecodes(int id) {
  if (id == AV_CODEC_ID_VP9) { VTRegisterSupplementalVideoDecoderIfAvailable(kCMVideoCodecType_VP9); return VTIsHardwareDecodeSupported(kCMVideoCodecType_VP9); }
  return VTIsHardwareDecodeSupported(id == AV_CODEC_ID_AV1 ? kCMVideoCodecType_AV1 : kCMVideoCodecType_H264);
}

bool nativeDecodesHdr() {   // some chips do 8-bit only: a session tells
  if (!nativeDecodes(AV_CODEC_ID_VP9)) return false;
  AVCodecParameters* p = avcodec_parameters_alloc();
  p->codec_type = AVMEDIA_TYPE_VIDEO; p->codec_id = AV_CODEC_ID_VP9; p->profile = 2; p->width = 1920; p->height = 1080;
  p->color_primaries = AVCOL_PRI_BT2020; p->color_trc = AVCOL_TRC_SMPTE2084; p->color_space = AVCOL_SPC_BT2020_NCL;
  const bool yes = Vp9Hardware(p, {1, 1000}).open();
  avcodec_parameters_free(&p);
  return yes;
}
bool isHdr(const AVCodecParameters* p) { return p->color_trc == AVCOL_TRC_SMPTE2084 || p->color_trc == AVCOL_TRC_ARIB_STD_B67; }

std::unique_ptr<VideoDecoder> makeVideoDecoder(const AVCodecParameters* p, AVRational tb, bool software, std::string& err) {
  const int id = p->codec_id;
  if (id != AV_CODEC_ID_VP9 && id != AV_CODEC_ID_H264 && id != AV_CODEC_ID_AV1) { err = std::string("video: no decoder for ") + avcodec_get_name(p->codec_id); return nullptr; }
  if (!software && nativeDecodes(id)) {
    if (id == AV_CODEC_ID_VP9) { if (p->profile <= 0 || p->profile == 2) { auto d = std::make_unique<Vp9Hardware>(p, tb); if (d->open()) return d; } }
    else if (id == AV_CODEC_ID_H264 && (p->extradata_size < 5 || p->extradata[0] == 0)) { auto d = std::make_unique<StreamHardware>(p, tb); if (d->open()) return d; }
    else if (p->extradata_size > 4 && p->extradata[0] != 0) {   // avcC and av1C, as MP4 has them
      const bool h264 = id == AV_CODEC_ID_H264;
      auto d = std::make_unique<PlainHardware>(p, tb, h264 ? kCMVideoCodecType_H264 : kCMVideoCodecType_AV1, h264 ? @"avcC" : @"av1C");
      if (d->open()) return d;
    }
  }
  if (id == AV_CODEC_ID_AV1) { auto d = std::make_unique<Av1Software>(p, tb); if (d->open()) return d; }
  else { auto d = std::make_unique<FfmpegSoftware>(p, tb); if (d->open()) return d; }
  err = std::string("video: the decoder for ") + avcodec_get_name(p->codec_id) + " does not start";
  return nullptr;
}

int replayFrozen(const char* file) {
  NSData* d = [NSData dataWithContentsOfFile:@(file)]; const uint8_t* b = (const uint8_t*)d.bytes; size_t at = 0;
  auto line = [&] { std::string l; while (at < d.length && b[at] != '\n') l += char(b[at++]); at++; return l; };
  auto block = [&](const uint8_t*& x, size_t& n) { uint32_t v; if (at + 4 > d.length) return false; memcpy(&v, b + at, 4); at += 4; if (v > d.length - at) return false; x = b + at; n = v; at += v; return true; };
  char codec[32] = "", whole[8] = ""; int w = 0, h = 0, ten = 0, full = 0, pri = 0, trc = 0, mat = 0, count = 0; const uint8_t* x = nullptr; size_t n = 0;
  if (line() != "BoxTube frozen decoder 1" || sscanf(line().c_str(), "%31s %d %d %d %d %d %d %d %d %7s", codec, &w, &h, &ten, &full, &pri, &trc, &mat, &count, whole) != 10 || !block(x, n)) { printf("not a .frozen file\n"); return 2; }
  const AVCodecDescriptor* k = avcodec_descriptor_get_by_name(codec); AVCodecParameters* p = avcodec_parameters_alloc();
  p->codec_type = AVMEDIA_TYPE_VIDEO; p->codec_id = k ? k->id : AV_CODEC_ID_NONE; p->width = w; p->height = h; p->color_range = full ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
  p->color_primaries = AVColorPrimaries(pri); p->color_trc = AVColorTransferCharacteristic(trc); p->color_space = AVColorSpace(mat); if (p->codec_id == AV_CODEC_ID_VP9 && ten) p->profile = 2;
  p->extradata = (uint8_t*)av_mallocz(n + AV_INPUT_BUFFER_PADDING_SIZE); memcpy(p->extradata, x, n); p->extradata_size = int(n);
  const bool vp9 = p->codec_id == AV_CODEC_ID_VP9, h264 = p->codec_id == AV_CODEC_ID_H264;
  Session s(p, vp9 ? kCMVideoCodecType_VP9 : h264 ? kCMVideoCodecType_H264 : kCMVideoCodecType_AV1, vp9 ? @"vpcC" : h264 ? @"avcC" : @"av1C", [NSData dataWithBytes:x length:n]);
  avcodec_parameters_free(&p);
  printf("%s %dx%d, %d samples, %s\n", codec, w, h, count, whole);
  int given = 0, pictures = 0; OSStatus status = noErr; const double t0 = clockNow();
  if (!s.open()) return 2;
  while (status != Session::kNoAnswer && block(x, n)) { CVPixelBufferRef out = s.decode(x, n, !given++, status); if (out) { pictures++; CVPixelBufferRelease(out); } }
  printf("given %d of %d, %d pictures in %.2f s: %s\n", given, count, pictures, clockNow() - t0, status == Session::kNoAnswer ? "FROZE AGAIN at the last one given" : "no freeze");
  return status == Session::kNoAnswer || given != count;
}
