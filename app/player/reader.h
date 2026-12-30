// What our players share: where the bytes come from, and FFmpeg taking the files apart, read ahead. The same code as in
// app/native-mac/nativeplayer.mm, which is to use this one once it can be built and tried there.
#pragma once
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

struct ByteSource {   // read by one thread; cancel from any
  virtual ~ByteSource() = default;
  virtual int64_t read(void* buf, int64_t n) = 0;   // blocks; 0 at the end, -1 on error
  virtual int64_t seek(int64_t pos) = 0;
  virtual int64_t size() = 0;
  virtual void cancel() {}
};

extern void (*playerLog)(const char* line);   // gets each line; stderr unless the app sets it
void playerSay(const char* format, ...);

constexpr double kReadAhead = 60;             // seconds read ahead (over SABR both tracks come together: not one far ahead)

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
      const AVMediaType type = k ? AVMEDIA_TYPE_AUDIO : AVMEDIA_TYPE_VIDEO;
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
      playerSay("player: the broadcast's times jump by %.1f s", double(off) / hz);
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
inline void drop(std::deque<AVPacket*>& q) { for (auto*& p : q) av_packet_free(&p); q.clear(); }
