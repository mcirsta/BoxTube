#include "nativeplayer.h"
#include "decoderfreeze.h"
#include "videodecoder.h"
#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
constexpr double kVideoAhead = 0.6, kAudioAhead = 2.0;   // seconds handed to the system beyond now
constexpr double kResume = 0.3;                          // and wanted before going on after running dry
constexpr double kRefill = 3;                           // seconds to have read before going on, when it was the network that ran dry
constexpr double kReadAhead = 60;                        // seconds read ahead (over SABR both tracks come together: not one far ahead)

double secs(CMTime t) { return CMTIME_IS_NUMERIC(t) ? CMTimeGetSeconds(t) : 0; }

// One file, read ahead on a thread of its own: its picture, its sound, or, live, both.
class Reader {
 public:
  Reader(std::unique_ptr<ByteSource> src, bool picture, bool sound, size_t maxBytes, bool live = false) : m_src(std::move(src)), m_max(maxBytes), m_live(live) { m_t[0].want = picture; m_t[1].want = sound; }
  ~Reader() { stop(); for (Track& t : m_t) clear(t); if (ic) avformat_close_input(&ic); if (m_io) { av_freep(&m_io->buffer); avio_context_free(&m_io); } }
  void cancel() { { std::lock_guard<std::mutex> g(m_lock); m_quit = true; } m_src->cancel(); m_wake.notify_all(); }
  bool open(std::string& err) { std::call_once(m_once, [this] { openNow(); }); err = m_err; return err.empty(); }   // blocks; of two callers the second waits for the first
  void seek(double t) { if (m_live) return; { std::lock_guard<std::mutex> g(m_lock); for (Track& k : m_t) clear(k); m_seek = true; m_to = t; m_eof = false; m_broken = false; } m_wake.notify_all(); }
  // Moves up to `want` packets into `to`; true if the file has no more after those.
  bool take(int track, std::deque<AVPacket*>& to, size_t want) {
    std::lock_guard<std::mutex> g(m_lock); Track& t = m_t[track];
    while (to.size() < want && !t.queue.empty()) { if (t.queue.front()->pts != AV_NOPTS_VALUE) t.begin = t.time(t.queue.front()->pts); to.push_back(t.queue.front()); m_bytes -= size_t(t.queue.front()->size); t.queue.pop_front(); }
    m_wake.notify_all();
    return t.queue.empty() && m_eof && !m_seek;
  }
  double end(int track) const { return m_t[track].end; }   // how far it has read, in seconds
  bool all() const { return m_eof; }
  bool broken() const { return m_broken; }    // it ended because the source failed
  AVStream* stream(int track) const { return m_t[track].st; }
  AVFormatContext* ic = nullptr;

 private:
  struct Track {
    bool want = false; AVStream* st = nullptr; std::deque<AVPacket*> queue; std::atomic<double> end{0};
    double begin = 0;   // the time of the last packet taken
    int64_t last = AV_NOPTS_VALUE, step = 0, shift = 0; int jumps = 0;   // live
    double time(int64_t ts) const { return ts == AV_NOPTS_VALUE ? 0 : ts * av_q2d(st->time_base); }
  };
  void openNow() {
    m_io = avio_alloc_context((unsigned char*)av_malloc(65536), 65536, 0, m_src.get(),
      [](void* u, uint8_t* b, int n) { const int64_t r = ((ByteSource*)u)->read(b, n); return r > 0 ? int(r) : r == 0 ? AVERROR_EOF : AVERROR(EIO); }, nullptr,
      m_live ? nullptr : +[](void* u, int64_t at, int whence) -> int64_t {
        auto* s = (ByteSource*)u;
        if (whence & AVSEEK_SIZE) return s->size();
        if ((whence & 3) == SEEK_END) at += s->size(); else if ((whence & 3) == SEEK_CUR) return AVERROR(EINVAL);
        return s->seek(at);
      });
    ic = avformat_alloc_context(); ic->pb = m_io;
    // FFmpeg takes AAC in a broadcast for certain only once a detector agrees, which this build leaves out: it would hold
    // back 5 MB of packets waiting for one. The broadcast itself names its codecs.
    if (m_live) ic->max_probe_packets = 1;
    int r = avformat_open_input(&ic, nullptr, nullptr, nullptr);
    // A broadcast says at its start which tracks it has. FFmpeg's closer look would read 5 MB of it, many seconds of waiting,
    // and cannot be cut short safely; what it would find out, the packets say as they come.
    if (r >= 0 && !m_live) r = avformat_find_stream_info(ic, nullptr);
    for (int k = 0; k < 2 && r >= 0; k++) if (m_t[k].want) {
      const FFmpegMediaType type = k ? AVMEDIA_TYPE_AUDIO : AVMEDIA_TYPE_VIDEO;
      if (m_live) { for (unsigned i = 0; i < ic->nb_streams && !m_t[k].st; i++) if (ic->streams[i]->codecpar->codec_type == type) m_t[k].st = ic->streams[i]; if (!m_t[k].st) r = AVERROR_STREAM_NOT_FOUND; }
      else if ((r = av_find_best_stream(ic, type, -1, -1, nullptr, 0)) >= 0) m_t[k].st = ic->streams[r];
    }
    if (r < 0) { char b[128]; av_strerror(r, b, sizeof b); m_err = std::string(m_live ? "live: " : m_t[0].want ? "video: " : "sound: ") + b; return; }
    for (unsigned i = 0; i < ic->nb_streams; i++) if (!trackOf(int(i))) ic->streams[i]->discard = AVDISCARD_ALL;
    m_thread = std::thread([this] { run(); });
  }
  Track* trackOf(int stream) { for (Track& t : m_t) if (t.st && t.st->index == stream) return &t; return nullptr; }
  // A broadcast's times begin anywhere, and can jump (an advert, the encoder started again): here they begin at 0 and go
  // on evenly. Both tracks take the same new shift, so that they stay together.
  void smooth(Track& t, AVPacket* p) {
    if (p->dts == AV_NOPTS_VALUE) p->dts = p->pts;
    if (p->dts == AV_NOPTS_VALUE) return;
    if (!m_begun) { m_begun = true; for (Track& k : m_t) if (k.st) k.shift = -av_rescale_q(p->dts, t.st->time_base, k.st->time_base); }
    const int64_t hz = llround(1 / av_q2d(t.st->time_base)), expected = t.last + t.step, off = p->dts + t.shift - expected;
    if (t.last != AV_NOPTS_VALUE && std::llabs(off) > 2 * hz) {
      const Track& o = &t == &m_t[0] ? m_t[1] : m_t[0];
      int64_t shift = t.shift - off;
      if (o.st && o.jumps > t.jumps) { const int64_t theirs = av_rescale_q(o.shift, o.st->time_base, t.st->time_base); if (std::llabs(theirs - shift) < hz) shift = theirs; }
      nativeSay("player: the broadcast's times jump by %.1f s", double(off) / hz);
      t.shift = shift; t.jumps++;
    }
    p->dts += t.shift; if (p->pts != AV_NOPTS_VALUE) p->pts += t.shift;
    if (t.last != AV_NOPTS_VALUE && p->dts > t.last && p->dts - t.last < hz) t.step = p->dts - t.last;
    t.last = p->dts;
  }
  void clear(Track& t) { for (auto*& p : t.queue) { m_bytes -= size_t(p->size); av_packet_free(&p); } t.queue.clear(); }
  void stop() { cancel(); if (m_thread.joinable()) m_thread.join(); }
  bool full() const {
    if (m_bytes >= m_max) return true;
    for (const Track& t : m_t) if (!t.queue.empty() && t.end - t.begin > kReadAhead) return true;
    return false;
  }
  void run() {
    pthread_setname_np("native reader");
    std::unique_lock<std::mutex> g(m_lock);
    while (!m_quit) {
      if (m_seek) {
        m_seek = false; const double to = m_to; Track& t = m_t[0].st ? m_t[0] : m_t[1]; t.end = t.begin = to;   // (a file to seek in has one track)
        g.unlock(); av_seek_frame(ic, t.st->index, int64_t(to / av_q2d(t.st->time_base)), AVSEEK_FLAG_BACKWARD); g.lock();
        continue;
      }
      if (m_eof || full()) { m_wake.wait_for(g, std::chrono::milliseconds(200)); continue; }
      g.unlock();
      AVPacket* p = av_packet_alloc(); int r; Track* t = nullptr;
      while ((r = av_read_frame(ic, p)) >= 0 && !(t = trackOf(p->stream_index))) av_packet_unref(p);
      if (r >= 0 && m_live) smooth(*t, p);
      g.lock();
      if (r < 0 || m_seek) { av_packet_free(&p); if (r < 0 && !m_seek) { m_broken = m_io->error < 0 && m_io->error != AVERROR_EOF && !m_quit; m_eof = true; } continue; }
      if (p->pts == AV_NOPTS_VALUE) p->pts = p->dts;
      t->queue.push_back(p); m_bytes += size_t(p->size); if (p->pts != AV_NOPTS_VALUE) t->end = std::max(t->end.load(), t->time(p->pts + p->duration));
    }
  }
  std::unique_ptr<ByteSource> m_src; size_t m_max; bool m_live, m_begun = false;
  std::once_flag m_once; std::string m_err;
  AVIOContext* m_io = nullptr;
  std::mutex m_lock; std::condition_variable m_wake; std::thread m_thread;
  Track m_t[2]; size_t m_bytes = 0;
  bool m_quit = false, m_seek = false; double m_to = 0;
  std::atomic<bool> m_eof{false}, m_broken{false};
};
// One track of a reader; for a broadcast, picture and sound are two of the same one.
struct Feed {
  std::shared_ptr<Reader> r; int track = 0;
  explicit operator bool() const { return bool(r); }
  bool open(std::string& err) const { return r->open(err); }
  bool take(std::deque<AVPacket*>& to, size_t want) const { return r->take(track, to, want); }
  void seek(double t) const { r->seek(t); }
  double end() const { return r->end(track); }
  bool all() const { return r->all(); }
  bool broken() const { return r->broken(); }
  AVStream* st() const { return r->stream(track); }
  double time(int64_t ts) const { return ts == AV_NOPTS_VALUE ? 0 : ts * av_q2d(st()->time_base); }
};
void drop(std::deque<AVPacket*>& q) { for (auto*& p : q) av_packet_free(&p); q.clear(); }
}

struct NativePlayer::Impl : std::enable_shared_from_this<NativePlayer::Impl> {
  NativePlayer* owner = nullptr;
  AVSampleBufferDisplayLayer* layer = nil;
  AVSampleBufferVideoRenderer* video = nil;
  AVSampleBufferAudioRenderer* audio = nil;
  AVSampleBufferRenderSynchronizer* clock = nil;
  NSTimer* timer = nil;
  bool open = false;

  // Set on the main thread, read by the two threads under the lock.
  std::mutex lock; std::condition_variable wake;
  int generation = 0; double target = 0; bool quit = false, software = false, live = false;
  std::string err;
  Feed vin, ain;   // empty: no picture, no sound
  std::thread vthread, athread;

  // What the threads have handed over, for the generation they are on.
  std::atomic<int> vgen{-1}, agen{-1};
  std::atomic<double> vend{0}, aend{0}, length{0}, frame{1 / 30.0};
  std::atomic<bool> veof{false}, aeof{false}, vopen{false}, aopen{false}, hardware{false}, hdr{false}, vfull{false}, vblocked{false};   // vblocked: the display takes no pictures (window covered)
  std::atomic<int> width{0}, height{0}, codec{0}, shown{0}, decoded{0}, keptHidden{0}, reshown{0}, failed{0}, switches{0}, soundGaps{0};
  std::atomic<int64_t> displayTotal{0}, displayDropped{0}; std::atomic<double> displayDelay{0};

  // Main thread only.
  bool paused = false, refill = false, holding = true, ended = false, primed = false, started = false, loop = false; double rate = 1; int stalls = 0; int64_t late = 0;

  double now() const { return secs(CMTimebaseGetTime(clock.timebase)); }
  void fail(const std::string& e) { std::lock_guard<std::mutex> g(lock); if (err.empty() && !quit) err = e; }
  bool stale(int gen) { std::lock_guard<std::mutex> g(lock); return quit || gen != generation; }
  void nap(int ms) { std::unique_lock<std::mutex> g(lock); if (!quit) wake.wait_for(g, std::chrono::milliseconds(ms)); }
  // True when a new position is to be started from (or, at the start, the first).
  bool restarted(int& gen, double& at) { std::lock_guard<std::mutex> g(lock); if (gen == generation) return false; gen = generation; at = target; return true; }
  bool done() { std::lock_guard<std::mutex> g(lock); return quit; }
  bool buffering() const { return (vin && vopen && !veof && !vin.all() && vin.end() - now() < 0.5) || (ain && aopen && !aeof && !ain.all() && ain.end() - now() < 0.5) || (vin && !vopen) || (ain && !aopen); }

  bool refilled() const { const double t = now(); return (!vin || vin.all() || vin.end() - t > kRefill) && (!ain || ain.all() || ain.end() - t > kRefill); }

  void videoLoop();
  void audioLoop();
  void tick();
};

// Pictures

void NativePlayer::Impl::videoLoop() {
  pthread_setname_np("native video");
  std::string e;
  if (!vin.open(e)) { fail(e); return; }
  const AVCodecParameters* par = vin.st()->codecpar;
  width = par->width; height = par->height; codec = par->codec_id; hdr = isHdr(par);
  if (!live && vin.r->ic->duration > 0) length = vin.r->ic->duration / double(AV_TIME_BASE);
  if (vin.st()->avg_frame_rate.num > 0) frame = 1 / av_q2d(vin.st()->avg_frame_rate);
  auto decoder = makeVideoDecoder(par, vin.st()->time_base, software, e);
  if (!decoder) { fail(e); return; }
  hardware = decoder->hardware(); vopen = true;

  std::deque<AVPacket*> q; CMVideoFormatDescriptionRef plain = nullptr;
  int gen = -1; double from = 0, readyAt = CACurrentMediaTime(); bool waitKey = true, drained = false;
  VideoDecoder::Counts before;   // of decoders no longer used

  const VideoDecoder::Show show = [&](CVPixelBufferRef b, double pts) {
    const double dur = frame;
    if (pts + dur <= from + 1e-4) return;                               // before the position sought: decoded only
    if (!plain || !CMVideoFormatDescriptionMatchesImageBuffer(plain, b)) {
      if (plain) CFRelease(plain);
      plain = nullptr; CMVideoFormatDescriptionCreateForImageBuffer(nullptr, b, &plain);
      width = int(CVPixelBufferGetWidth(b)); height = int(CVPixelBufferGetHeight(b));   // a broadcast can change it
    }
    if (vblocked && pts + dur < now()) { vend = pts + dur; return; }
    CMSampleTimingInfo t = {CMTimeMakeWithSeconds(dur, 90000), CMTimeMakeWithSeconds(pts, 90000), kCMTimeInvalid};
    CMSampleBufferRef s = nullptr;
    if (CMSampleBufferCreateReadyWithImageBuffer(nullptr, b, plain, &t, &s) == noErr) { [video enqueueSampleBuffer:s]; CFRelease(s); shown++; vend = pts + dur; }
  };
  auto count = [&] {
    const auto& c = decoder->counts;
    decoded = before.decoded + c.decoded; keptHidden = before.keptHidden + c.keptHidden; reshown = before.reshown + c.reshown; failed = before.failed + c.failed;
  };

  while (!done()) @autoreleasepool {
    if (restarted(gen, from)) {
      [video flush];
      drop(q); decoder->reset();
      if (gen > 0 || from > 0) vin.seek(from);
      waitKey = true; drained = false; vend = from; veof = false; vfull = vblocked = false; readyAt = CACurrentMediaTime(); vgen = gen;
    }
    if (video.status == AVQueuedSampleBufferRenderingStatusFailed || video.requiresFlushToResumeDecoding) { nativeSay("display: %s", video.error ? video.error.description.UTF8String : "wants to start again"); [video flush]; }
    const bool all = vin.take(q, decoder->lookahead() + 1);
    if (stale(gen)) continue;
    if (q.empty() && all) {
      if (!drained) { drained = true; decoder->drain(show); count(); }
      veof = true; nap(20); continue;
    }
    if (q.size() <= decoder->lookahead() && !all) { nap(5); continue; }  // what comes after the packet is not read yet
    // A display that takes nothing (the window covered) holds nothing up: the sound goes on, pictures too late are left out.
    // (Not ready for a moment only is a full queue.)
    const double wall = CACurrentMediaTime();
    const bool ready = video.readyForMoreMediaData;
    vfull = !ready;   // it takes a dozen pictures or so: at 60 a second only 0.2 s
    if (ready) { readyAt = wall; vblocked = false; }
    else if (wall - readyAt < 0.4) { nap(5); continue; }
    else vblocked = true;
    if (vend - std::max(now(), from) > (vblocked ? 0 : kVideoAhead)) { nap(5); continue; }

    AVPacket* p = q.front(); q.pop_front();
    if (waitKey && !(p->flags & AV_PKT_FLAG_KEY)) { av_packet_free(&p); continue; }
    waitKey = false;
    if (live && !q.empty()) { const double d = vin.time(q.front()->dts) - vin.time(p->dts); if (d > 0.005 && d < 0.5) frame = d; }
    static const int failAt = getenv("BOXTUBE_TEST_DECODER_FAILS") ? atoi(getenv("BOXTUBE_TEST_DECODER_FAILS")) : 0;   // test hook: hardware decoding ends after so many pictures
    const auto r = failAt && decoder->hardware() && decoder->counts.decoded >= failAt ? VideoDecoder::UseSoftware : decoder->decode(p, q, show);
    av_packet_free(&p); count();
    if (r == VideoDecoder::UseSoftware && !stale(gen)) {
      if (!decoder->hardware()) { fail("video: cannot be decoded"); break; }
      // On in software from the picture after the last one shown, decoding again from the key frame before it.
      nativeSay("player: software decoding from %.2f s on", vend.load());
      before.decoded = decoded; before.keptHidden = keptHidden; before.reshown = reshown; before.failed = failed;
      AVCodecParameters* now = avcodec_parameters_alloc(); avcodec_parameters_copy(now, par);
      if (const auto h = decoder->headers(); !h.empty()) {
        av_freep(&now->extradata); now->extradata = (uint8_t*)av_mallocz(h.size() + AV_INPUT_BUFFER_PADDING_SIZE); memcpy(now->extradata, h.data(), h.size()); now->extradata_size = int(h.size());
      }
      decoder = makeVideoDecoder(now, vin.st()->time_base, true, e);
      avcodec_parameters_free(&now);
      if (!decoder) { fail(e); break; }
      hardware = false; switches++;
      waitKey = true;
      if (!live) { from = vend; drop(q); vin.seek(from); }   // (live: from the next key frame)
    }
  }
  drop(q);
  if (plain) CFRelease(plain);
}

// Sound

void NativePlayer::Impl::audioLoop() {
  pthread_setname_np("native sound");
  std::string e;
  if (!ain.open(e)) { fail(e); return; }
  const AVCodecParameters* par = ain.st()->codecpar;
  const AVCodec* c = avcodec_find_decoder(par->codec_id);
  AVCodecContext* x = c ? avcodec_alloc_context3(c) : nullptr;
  if (x) { avcodec_parameters_to_context(x, par); x->pkt_timebase = ain.st()->time_base; }
  if (!x || avcodec_open2(x, c, nullptr) < 0) { fail(std::string("sound: no decoder for ") + avcodec_get_name(par->codec_id)); avcodec_free_context(&x); return; }
  if (!vin && ain.r->ic->duration > 0) length = ain.r->ic->duration / double(AV_TIME_BASE);
  aopen = true;
  AVFrame* f = av_frame_alloc(); std::deque<AVPacket*> q;
  CMAudioFormatDescriptionRef fd = nullptr; int fdRate = 0, fdCh = 0;
  int gen = -1; double from = 0; bool drained = false; int64_t next = -1;   // the sample the next buffer starts at

  auto play = [&] {
    const int n = f->nb_samples, ch = f->ch_layout.nb_channels, hz = f->sample_rate;
    const bool planar = f->format == AV_SAMPLE_FMT_FLTP;
    if (n <= 0 || (!planar && f->format != AV_SAMPLE_FMT_FLT)) return;
    const bool timed = f->best_effort_timestamp != AV_NOPTS_VALUE;       // in a broadcast only some sound has a time of its own
    if (!timed && next < 0) return;
    const int64_t at = timed ? llround(ain.time(f->best_effort_timestamp) * hz) : next;
    if (next < 0 || fdRate != hz) next = at;
    else if (std::llabs(at - next) > hz / 50) { next = at; soundGaps++; }  // the file's times are rounded: count samples instead
    const int64_t start = next; next += n;
    if (double(next) / hz <= from) return;
    if (!fd || fdRate != hz || fdCh != ch) {
      if (fd) CFRelease(fd);
      fd = nullptr; fdRate = hz; fdCh = ch;
      AudioStreamBasicDescription d = {double(hz), kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked, UInt32(4 * ch), 1, UInt32(4 * ch), UInt32(ch), 32, 0};
      AudioChannelLayout l = {}; l.mChannelLayoutTag = ch == 1 ? kAudioChannelLayoutTag_Mono : ch == 2 ? kAudioChannelLayoutTag_Stereo : ch == 6 ? kAudioChannelLayoutTag_WAVE_5_1_A : (kAudioChannelLayoutTag_DiscreteInOrder | UInt32(ch));
      CMAudioFormatDescriptionCreate(nullptr, &d, sizeof l, &l, 0, nullptr, nullptr, &fd);
    }
    const size_t bytes = size_t(n) * size_t(ch) * 4;
    CMBlockBufferRef bb = nullptr; char* to = nullptr;
    CMBlockBufferCreateWithMemoryBlock(nullptr, nullptr, bytes, nullptr, nullptr, 0, bytes, kCMBlockBufferAssureMemoryNowFlag, &bb);
    CMBlockBufferGetDataPointer(bb, 0, nullptr, nullptr, &to);
    if (planar) { float* o = (float*)to; for (int k = 0; k < ch; k++) { const float* s = (const float*)f->extended_data[k]; for (int i = 0; i < n; i++) o[i * ch + k] = s[i]; } }
    else memcpy(to, f->data[0], bytes);
    CMSampleBufferRef sb = nullptr;
    CMAudioSampleBufferCreateReadyWithPacketDescriptions(nullptr, bb, fd, n, CMTimeMake(start, hz), nullptr, &sb);
    if (sb) { [audio enqueueSampleBuffer:sb]; CFRelease(sb); aend = double(next) / hz; }
    CFRelease(bb);
  };

  while (!done()) @autoreleasepool {
    if (restarted(gen, from)) {
      [audio flush]; avcodec_flush_buffers(x); drop(q);
      if (gen > 0 || from > 0) ain.seek(std::max(0.0, from - 0.08));    // Opus needs 80 ms to settle
      drained = false; next = -1; aend = from; aeof = false; agen = gen;
    }
    if (audio.status == AVQueuedSampleBufferRenderingStatusFailed) { nativeSay("sound: %s", audio.error ? audio.error.description.UTF8String : "?"); [audio flush]; nap(200); }
    const bool all = ain.take(q, 4);
    if (stale(gen)) continue;
    if (q.empty()) {
      if (!all) { nap(5); continue; }
      if (!drained) { drained = true; avcodec_send_packet(x, nullptr); while (avcodec_receive_frame(x, f) >= 0) play(); }
      aeof = true; nap(20); continue;
    }
    if (!audio.readyForMoreMediaData || aend - std::max(now(), from) > kAudioAhead) { nap(10); continue; }
    AVPacket* p = q.front(); q.pop_front();
    avcodec_send_packet(x, p); av_packet_free(&p);
    while (avcodec_receive_frame(x, f) >= 0) play();
  }
  drop(q); av_frame_free(&f); avcodec_free_context(&x); if (fd) CFRelease(fd);
}

// The clock: runs when both have something to play, stops when either runs dry.

void NativePlayer::Impl::tick() {
  int gen; std::string e; { std::lock_guard<std::mutex> g(lock); gen = generation; e = err; }
  const bool wasHolding = holding, wasEnded = ended, wasPaused = paused, wasStarted = started, news = !e.empty() && clock.rate != 0;
  if (vin && vopen && layer.wantsExtendedDynamicRangeContent != hdr) layer.wantsExtendedDynamicRangeContent = hdr;   // the screen makes room for highlights
  const double t = now(), enough = primed ? kResume : 0.1;
  const bool v = !vin || (vgen == gen && (veof || vblocked || vend - t > enough || (vfull && vend - t > 0.05))), a = !ain || (agen == gen && (aeof || aend - t > enough));
  const bool dry = (vin && !veof && !vblocked && vend - t < 0.02) || (ain && !aeof && aend - t < 0.02);
  if (!e.empty()) { if (clock.rate != 0) clock.rate = 0; holding = true; }
  else if (holding && v && a && (!refill || refilled())) { holding = refill = false; primed = started = true; if (!paused) [clock setRate:float(rate) time:clock.currentTime]; }
  else if (!holding && !paused && dry) { holding = true; stalls++; refill = buffering(); if (!refill) late += int64_t(kResume / frame) + 1; clock.rate = 0;
    nativeSay("player: the picture stops at %.2f s, %s: pictures ready for %.2f s, sound for %.2f s", t, refill ? "more has to arrive" : "decoding is behind", vin ? vend - t : 0, ain ? aend - t : 0); }
  if (!holding && !ended && !paused && (!vin || veof) && (!ain || aeof) && t >= std::max(vin ? vend.load() : 0, ain ? aend.load() : 0) - 0.02) {
    if ((vin && vin.broken()) || (ain && ain.broken())) { fail("the connection was lost"); return; }
    if (loop && !live) { owner->seek(0); return; }
    ended = paused = true; clock.rate = 0;
  }
  if ((holding != wasHolding || ended != wasEnded || paused != wasPaused || started != wasStarted || news) && owner && owner->changed) owner->changed();
}

NativePlayer::NativePlayer() : d(std::make_shared<Impl>()) {
  d->owner = this;
  d->layer = [AVSampleBufferDisplayLayer layer];
  d->layer.videoGravity = AVLayerVideoGravityResizeAspect;
  d->layer.backgroundColor = NSColor.blackColor.CGColor;
}
NativePlayer::~NativePlayer() { d->owner = nullptr; close(); [d->layer removeFromSuperlayer]; }
void* NativePlayer::layer() const { return (__bridge void*)d->layer; }
bool NativePlayer::isOpen() const { return d->open; }

void NativePlayer::open(std::unique_ptr<ByteSource> v, std::unique_ptr<ByteSource> a, double start, bool paused, bool keepPicture) {
  close(keepPicture);
  if (v) d->vin = {std::make_shared<Reader>(std::move(v), true, false, 64 << 20), 0};
  if (a) d->ain = {std::make_shared<Reader>(std::move(a), false, true, 8 << 20), 1};
  d->live = false; begin(start, paused);
}
void NativePlayer::openLive(std::unique_ptr<ByteSource> s, bool paused) {
  close();
  const auto r = std::make_shared<Reader>(std::move(s), true, true, 64 << 20, true);
  d->vin = {r, 0}; d->ain = {r, 1};
  d->live = true; begin(0, paused);
}
void NativePlayer::begin(double start, bool paused) {
  if (!d->clock) {   // kept for the next videos: a renderer leaves its clock only some time after being told to
    d->video = d->layer.sampleBufferRenderer;
    d->audio = [AVSampleBufferAudioRenderer new];
    d->audio.audioTimePitchAlgorithm = AVAudioTimePitchAlgorithmTimeDomain;
    d->clock = [AVSampleBufferRenderSynchronizer new];
    d->clock.delaysRateChangeUntilHasSufficientMediaData = NO;   // tick() sees to it
    [d->clock addRenderer:d->video]; [d->clock addRenderer:d->audio];
  }
  [d->clock setRate:0 time:CMTimeMakeWithSeconds(start, 90000)];
  d->generation = 0; d->target = start; d->quit = false; d->software = software; d->err.clear();
  d->vgen = d->agen = -1; d->vend = d->aend = start; d->length = 0; d->veof = d->aeof = d->vopen = d->aopen = d->hardware = d->vblocked = false;
  for (auto* n : {&d->width, &d->height, &d->codec, &d->shown, &d->decoded, &d->keptHidden, &d->reshown, &d->failed, &d->switches, &d->soundGaps}) *n = 0;
  d->stalls = 0; d->late = 0; d->refill = false; d->holding = true; d->ended = d->primed = d->started = false; d->paused = paused;
  d->open = true;
  Impl* i = d.get();   // both threads end in close()
  if (d->vin) d->vthread = std::thread([i] { i->videoLoop(); });
  if (d->ain) d->athread = std::thread([i] { i->audioLoop(); });
  std::weak_ptr<Impl> w = d;
  d->timer = [NSTimer timerWithTimeInterval:0.03 repeats:YES block:^(NSTimer*) { if (auto s = w.lock()) s->tick(); }];
  d->timer.tolerance = 0.01;
  [NSRunLoop.mainRunLoop addTimer:d->timer forMode:NSRunLoopCommonModes];
}

void NativePlayer::close(bool keepPicture) {
  if (d->open) {
    d->open = false;
    [d->timer invalidate]; d->timer = nil;
    d->clock.rate = 0;
    { std::lock_guard<std::mutex> g(d->lock); d->quit = true; }
    d->wake.notify_all();
    if (d->vin) d->vin.r->cancel();
    if (d->ain) d->ain.r->cancel();
    if (d->vthread.joinable()) d->vthread.join();
    if (d->athread.joinable()) d->athread.join();
    d->vin = d->ain = {};
    [d->audio flush];
  }
  if (d->video) [d->video flushWithRemovalOfDisplayedImage:!keepPicture completionHandler:nil];
}

void NativePlayer::setPaused(bool on) {
  if (!d->open || d->paused == on) return;
  if (!on && d->ended) { if (!d->live) { d->paused = false; seek(0); } return; }
  d->paused = on;
  if (on) d->clock.rate = 0; else if (!d->holding) [d->clock setRate:float(d->rate) time:d->clock.currentTime];
  if (changed) changed();
}
void NativePlayer::seek(double t) {
  if (!d->open || d->live) return;
  t = std::max(0.0, d->length > 0 ? std::min(t, d->length - 0.1) : t);
  d->ended = false; d->holding = true; d->primed = d->refill = false;
  [d->clock setRate:0 time:CMTimeMakeWithSeconds(t, 90000)];
  { std::lock_guard<std::mutex> g(d->lock); d->generation++; d->target = t; }
  d->wake.notify_all();
  if (changed) changed();
}
void NativePlayer::step(int direction) {
  if (!d->open || !d->vin) return;
  setPaused(true);
  if (d->holding) return;   // still at the last step
  const double t = d->now(), f = d->frame;
  if (direction < 0) { if (t > 0) seek(t - f); return; }   // (not live)
  if (t + f < d->vend) [d->clock setRate:0 time:CMTimeMakeWithSeconds(t + f, 90000)];   // the next picture is there already
}
void NativePlayer::setRate(double r) { d->rate = r; if (d->open && !d->paused && !d->holding) d->clock.rate = float(r); }
void NativePlayer::setVolume(double v, bool muted) { d->audio.volume = float(v); d->audio.muted = muted; }
void NativePlayer::setLoop(bool on) { d->loop = on; }
double NativePlayer::position() const { return d->open ? d->now() : 0; }
double NativePlayer::duration() const { return d->length; }
bool NativePlayer::paused() const { return d->paused; }
bool NativePlayer::waiting() const { return d->holding && !d->ended; }
bool NativePlayer::started() const { return d->started; }
bool NativePlayer::ended() const { return d->ended; }
std::string NativePlayer::error() const { std::lock_guard<std::mutex> g(d->lock); return d->err; }
NativePlayer::Stats NativePlayer::stats() {
  Stats s; s.width = d->width; s.height = d->height; s.decoded = d->decoded; s.shown = d->shown; s.keptHidden = d->keptHidden; s.reshown = d->reshown;
  s.failed = d->failed; s.stalls = d->stalls; s.switches = d->switches; s.soundGaps = d->soundGaps; s.hardware = d->hardware; s.hdr = d->vin && d->hdr; s.late = d->late;
  s.codec = d->codec == AV_CODEC_ID_VP9 ? "VP9" : d->codec == AV_CODEC_ID_H264 ? "H.264" : d->codec == AV_CODEC_ID_AV1 ? "AV1" : "";
  s.displayTotal = d->displayTotal; s.displayDropped = d->displayDropped; s.displayDelay = d->displayDelay;
  if (!d->open) return s;
  const double t = d->now(); s.videoAhead = d->vend - t; s.audioAhead = d->aend - t; s.dry = d->holding && (d->refill || d->buffering());
  double b = 1e9; if (d->vin) b = d->vin.end() - t; if (d->ain) b = std::min(b, d->ain.end() - t);
  s.buffered = std::max(0.0, b);
  std::weak_ptr<Impl> w = d;
  [d->video loadVideoPerformanceMetricsWithCompletionHandler:^(AVVideoPerformanceMetrics* m) {
    if (auto i = w.lock(); i && m) { i->displayTotal = m.totalNumberOfFrames; i->displayDropped = m.numberOfDroppedFrames; i->displayDelay = m.totalAccumulatedFrameDelay; }
  }];
  return s;
}
