#include "sound.h"
#include "wayland.h"
#include "../player/reader.h"
#include "../player/tempo.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

namespace {
constexpr double kBuffer = 0.06;       // seconds kept ready for PipeWire's own thread; more where it asks for much at once
constexpr int kRing = 1 << 16;         // frames: far more, so that what is written after a seek never meets what is being read
double now() { return monotonicNow(); }
}

struct SoundOut::Impl {
  SoundOut* q; std::thread thread;
  int wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);   // PipeWire's thread writes to it as well
  void stir() const { const uint64_t one = 1; [[maybe_unused]] const auto n = write(wake, &one, 8); }

  mutable std::mutex lock;   // all of these
  std::deque<SoundPiece> pieces; int used = 0;   // used: frames of the first already given
  bool quit = false, on = false, flush = false, again = false, none = false; float gain = 1; double speed = 1; Stats st;

  // Between the output's thread and PipeWire's, which runs in real time and takes no locks. Frames are counted from the opening.
  std::vector<float> ring; int channels = 0, rate = 0;
  std::atomic<int64_t> written{0}, read{0}, from{0};   // from: what was written before is forgotten
  std::atomic<bool> gate{false}, broken{false};        // gate: open, it plays; else silence, and nothing is taken
  std::atomic<int> asked{0}, turns{0};                 // frames PipeWire wants at once; times it came
  std::atomic<unsigned> odd{0}; std::atomic<int64_t> frame{-1}; std::atomic<double> heardAtT{0}, cycle{0};   // this frame is heard at that time; said in that cycle. (odd: being written)

  // The output's thread only.
  pw_thread_loop* loop = nullptr; pw_stream* stream = nullptr; spa_hook hook{};
  float last = 1; bool filled = false, runs = false, active = false;   // filled: something was written since the last reset
  struct Mark { int64_t frame; double media, speed; }; std::deque<Mark> marks;   // from this frame on, the sound is of that time, and goes on at that speed
  Tempo tempo; bool stretching = false;   // the sound goes through it: at another speed, and until it is empty again
  double retryAt = 0, ranSince = 0, idleSince = 0, lateBy = 0.05, turnAt = 0; int64_t runFrom = 0; int turned = 0;

  // ---- PipeWire's thread
  static void process(void* u) {
    auto* d = static_cast<Impl*>(u); pw_buffer* b = pw_stream_dequeue_buffer(d->stream);
    if (!b) return;
    spa_data& s = b->buffer->datas[0]; const int ch = d->channels, stride = 4 * ch;
    int n = s.data ? int(s.maxsize) / stride : 0; if (b->requested) n = std::min(n, int(std::min<uint64_t>(b->requested, 1 << 20)));
    auto* o = static_cast<float*>(s.data); int k = 0;
    if (d->gate.load(std::memory_order_acquire)) {
      const int64_t w = d->written.load(std::memory_order_acquire), r = std::max(d->read.load(std::memory_order_relaxed), d->from.load(std::memory_order_acquire));
      k = int(std::clamp<int64_t>(w - r, 0, n));
      for (int done = 0; done < k;) { const int at = int((r + done) % kRing), m = std::min(k - done, kRing - at); memcpy(o + done * ch, d->ring.data() + size_t(at) * size_t(ch), size_t(m) * size_t(stride)); done += m; }
      pw_time t{};
      if (k && pw_stream_get_time_n(d->stream, &t, sizeof t) >= 0 && t.rate.denom) {
        const double later = double(t.delay) * t.rate.num / t.rate.denom + double(t.buffered + t.queued) / d->rate;
        d->odd.fetch_add(1, std::memory_order_acq_rel);
        d->frame.store(r, std::memory_order_relaxed); d->cycle.store(double(t.now) * 1e-9, std::memory_order_relaxed); d->heardAtT.store(double(t.now) * 1e-9 + std::max(0.0, later), std::memory_order_relaxed);
        d->odd.fetch_add(1, std::memory_order_release);
      }
      d->read.store(r + k, std::memory_order_release);
    }
    if (n > k) memset(o + k * ch, 0, size_t(n - k) * size_t(stride));
    s.chunk->offset = 0; s.chunk->stride = stride; s.chunk->size = uint32_t(n * stride); b->size = uint64_t(n);
    pw_stream_queue_buffer(d->stream, b);
    d->asked.store(n, std::memory_order_relaxed); d->turns.fetch_add(1, std::memory_order_release); d->stir();
  }
  static void state(void* u, pw_stream_state, pw_stream_state now, const char* why) {
    auto* d = static_cast<Impl*>(u);
    if (now != PW_STREAM_STATE_ERROR && now != PW_STREAM_STATE_UNCONNECTED) return;
    if (why) playerSay("sound: PipeWire: %s", why);
    d->broken = true; d->stir();
  }

  // ---- the output's own
  void close() {
    if (stream) { pw_thread_loop_lock(loop); spa_hook_remove(&hook); pw_stream_destroy(stream); stream = nullptr; pw_thread_loop_unlock(loop); }
    filled = runs = active = stretching = false; gate = false; broken = false; marks.clear(); std::lock_guard<std::mutex> g(lock); st.device = false;
  }
  void reset() { stretching = false; stop(); from.store(written, std::memory_order_release); filled = false; marks.clear(); }
  void stop() { if (runs) idleSince = now(); runs = false; gate.store(false, std::memory_order_release); }
  void activate(bool yes) { if (active == yes) return; active = yes; pw_thread_loop_lock(loop); pw_stream_set_active(stream, yes); pw_thread_loop_unlock(loop); }
  void start() { activate(true); runFrom = std::max(read.load(), from.load()); ranSince = turnAt = now(); turned = turns; runs = true; gate.store(true, std::memory_order_release); }

  bool open(int r, int ch) {
    close();
    { std::lock_guard<std::mutex> g(lock); if (none) return false; }
    const auto failed = [&](const char* why) { if (!retryAt) playerSay("sound: no output (%s), the video goes on without", why); close(); return false; };
    if (!loop) { loop = pw_thread_loop_new("BoxTube sound", nullptr); if (loop && pw_thread_loop_start(loop) < 0) { pw_thread_loop_destroy(loop); loop = nullptr; } }
    if (!loop) return failed("no PipeWire");
    rate = r; channels = ch; ring.assign(size_t(kRing) * size_t(ch), 0.f); written = read = from = 0; frame = -1; asked = 0;
    static const pw_stream_events events = [] { pw_stream_events e{}; e.version = PW_VERSION_STREAM_EVENTS; e.state_changed = state; e.process = process; return e; }();
    uint8_t room[1024]; spa_pod_builder b; spa_pod_builder_init(&b, room, sizeof room);
    spa_audio_info_raw i{}; i.format = SPA_AUDIO_FORMAT_F32; i.rate = uint32_t(r); i.channels = uint32_t(ch);
    static const uint32_t places[8] = {SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR, SPA_AUDIO_CHANNEL_FC, SPA_AUDIO_CHANNEL_LFE, SPA_AUDIO_CHANNEL_RL, SPA_AUDIO_CHANNEL_RR, SPA_AUDIO_CHANNEL_SL, SPA_AUDIO_CHANNEL_SR};
    if (ch == 1) i.position[0] = SPA_AUDIO_CHANNEL_MONO; else if (ch == 2 || ch == 6 || ch == 8) std::copy(places, places + ch, i.position); else i.flags = SPA_AUDIO_FLAG_UNPOSITIONED;
    const spa_pod* params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &i)};
    const std::string latency = "1024/" + std::to_string(r);
    pw_thread_loop_lock(loop);
    stream = pw_stream_new(core(), "BoxTube", pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Movie", PW_KEY_APP_NAME, "BoxTube", PW_KEY_APP_ICON_NAME, "boxtube", PW_KEY_NODE_NAME, "BoxTube", PW_KEY_NODE_LATENCY, latency.c_str(), nullptr));
    int e = -1;
    if (stream) {
      pw_stream_add_listener(stream, &hook, &events, this);
      e = pw_stream_connect(stream, PW_DIRECTION_OUTPUT, PW_ID_ANY, pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS | PW_STREAM_FLAG_INACTIVE), params, 1);
    }
    pw_thread_loop_unlock(loop);
    if (e < 0) return failed(strerror(-e));
    broken = false; retryAt = 0;
    playerSay("sound: output opened, %d Hz, %d channels", r, ch);
    std::lock_guard<std::mutex> g(lock); st.opened++; st.buffer = kBuffer; st.device = true; return true;
  }
  // The connection to PipeWire: made with the loop locked, and again when it is gone.
  pw_context* context = nullptr; pw_core* connection = nullptr; spa_hook coreHook{}; bool coreGone = false;
  pw_core* core() {
    if (connection && coreGone) { spa_hook_remove(&coreHook); pw_core_disconnect(connection); connection = nullptr; }
    if (!context) context = pw_context_new(pw_thread_loop_get_loop(loop), nullptr, 0);
    if (!connection && context && (connection = pw_context_connect(context, nullptr, 0))) {
      static const pw_core_events events = [] { pw_core_events e{}; e.version = PW_VERSION_CORE_EVENTS;
        e.error = [](void* u, uint32_t id, int, int res, const char*) { auto* d = static_cast<Impl*>(u); if (id == PW_ID_CORE && res == -EPIPE) { d->coreGone = d->broken = true; d->stir(); } }; return e; }();
      coreGone = false; pw_core_add_listener(connection, &coreHook, &events, this);
    }
    return connection;
  }

  // What is heard now, from what PipeWire's thread said last.
  void heardAt() {
    if (!runs || !filled || marks.empty()) return;
    unsigned a; int64_t f; double at, said;
    do { a = odd.load(std::memory_order_acquire); f = frame.load(std::memory_order_relaxed); at = heardAtT.load(std::memory_order_relaxed); said = cycle.load(std::memory_order_relaxed); std::atomic_thread_fence(std::memory_order_acquire); } while ((a & 1) || a != odd.load(std::memory_order_relaxed));
    const double t = now();
    if (f < runFrom || said < ranSince - 0.001 || t - said > 0.2) return;
    lateBy = std::clamp(at - said, 0.0, 0.5);
    const double here = double(f) + (t - at) * rate;
    if (here < double(runFrom) || here >= double(written)) return;   // not yet, or run dry
    while (marks.size() > 1 && double(marks[1].frame) <= here) marks.pop_front();
    if (here < double(marks[0].frame)) return;
    q->heard(t, marks[0].media + (here - double(marks[0].frame)) / rate * marks[0].speed, marks[0].speed);
  }

  void feed() {
    const int size = std::min(kRing / 2, std::max(int(kBuffer * rate), 3 * asked.load())), full = int(written - std::max(read.load(std::memory_order_acquire), from.load())), n = size - full;
    if (n <= 0) return;
    double join = -1;
    if (!filled) join = q->clock(now() + lateBy);   // the clock may be running already: from where it will be when this is heard
    std::unique_lock<std::mutex> g(lock);
    if (flush) return;
    if (join >= 0) stretching = false;
    if (join >= 0) while (!pieces.empty()) {      // what is over by then is left out
      const SoundPiece& p = pieces.front(); const int skip = int(std::max(0.0, std::ceil((join - p.at) * p.rate - 0.5)));
      if (skip < p.frames()) { used = std::max(used, skip); break; }
      pieces.pop_front(); used = 0;
    }
    const double sp = speed; const size_t ch = size_t(channels);
    const auto more = [&] { return !pieces.empty() && pieces.front().rate == rate && pieces.front().channels == channels; };
    const auto time = [&] { return pieces.front().at + double(used) / rate; };
    const auto use = [&](int k) { used += k; if (used >= pieces.front().frames()) { pieces.pop_front(); used = 0; } };
    if (!more() && !stretching) return;
    given.resize(size_t(n) * ch); float* o = given.data(); int done = 0; const int64_t start = written;
    const auto mark = [&](double at) {   // where the time does not go on as it did
      const Mark* m = marks.empty() ? nullptr : &marks.back();
      if (!m || m->speed != sp || std::abs(m->media + double(start + done - m->frame) / rate * sp - at) > 0.002) marks.push_back({start + done, at, sp});
    };
    // Its own beginning is still to come: silence until then.
    if (const double silent = join >= 0 ? (time() - join) / sp : 0; silent > 0.001) { const int k = int(std::min<double>(n, silent * rate)); mark(join); memset(o, 0, size_t(k) * ch * 4); done = k; }
    while (done < n) {
      float* e = o + size_t(done) * ch; int k = 0;
      if (sp != 1 && !stretching) { if (!more()) break; tempo.begin(channels, rate, time()); stretching = true; }
      if (stretching) {
        for (int want; sp != 1 && (want = tempo.needed(sp)) > 0 && more();) {
          if (std::abs(time() - tempo.end()) > 0.02) tempo.begin(channels, rate, time());   // the file's time jumps
          want = std::min(want, pieces.front().frames() - used); tempo.add(pieces.front().samples.data() + size_t(used) * ch, want); use(want);
        }
        const double at = tempo.at(sp); k = tempo.take(e, n - done, sp);
        if (!k) { if (sp == 1) { stretching = false; if (more()) continue; } break; }
        mark(at);
      } else {
        if (!more()) break;
        k = std::min(pieces.front().frames() - used, n - done); mark(time()); memcpy(e, pieces.front().samples.data() + size_t(used) * ch, size_t(k) * ch * 4); use(k);
      }
      done += k;
    }
    const float to = gain, step = (to - last) / float(std::max(done, 1)); float v = last;
    for (int i = 0; i < done; i++) { v += step; for (size_t c = 0; c < ch; c++) *o++ *= v; }
    if (done) last = to;
    const bool few = pieces.size() < 8; g.unlock();
    for (int put = 0; put < done;) { const int at = int((start + put) % kRing), m = std::min(done - put, kRing - at); memcpy(ring.data() + size_t(at) * ch, given.data() + size_t(put) * ch, size_t(m) * ch * 4); put += m; }
    written.store(start + done, std::memory_order_release); filled = filled || done;
    if (few) q->low();
  }
  std::vector<float> given;

  void work() {
    pw_init(nullptr, nullptr);
    for (;;) {
      bool play, forget, other; int r = 0, ch = 0;
      {
        std::lock_guard<std::mutex> g(lock);
        if (quit) break;
        play = on; forget = flush; other = again; flush = again = false;
        if (!pieces.empty()) { r = pieces.front().rate; ch = pieces.front().channels; }
      }
      if (other) { playerSay("sound: the output changes"); close(); retryAt = 0; }
      if (stream && broken) { playerSay("sound: the output is gone"); close(); }
      if (forget && stream) reset();
      if (play && r && (!stream || r != rate || ch != channels) && now() >= retryAt) if (!open(r, ch)) retryAt = now() + 1;
      // PipeWire may be there and have no device to play on: then it does not come for sound.
      bool alive = stream;
      if (stream && runs) { if (turns != turned) { turned = turns; turnAt = now(); } alive = now() - turnAt < 0.5; std::lock_guard<std::mutex> g(lock); if (st.device != alive) { playerSay(alive ? "sound: there is an output again" : "sound: no output takes it, the video goes on without"); st.device = alive; dead = !alive; } }
      if (play && stream && alive && dead) { dead = false; reset(); }   // it joins anew
      if (play && (!stream || !alive)) {   // no output: what is over is let go, as if it had been heard
        const double t = q->clock(now()); bool few;
        { std::lock_guard<std::mutex> g(lock); while (!pieces.empty() && pieces.front().at + double(pieces.front().frames()) / pieces.front().rate < t) { pieces.pop_front(); used = 0; } few = pieces.size() < 8; }
        if (few) q->low();
      }
      if (stream && play && alive) { feed(); if (filled && (!runs || !gate)) start(); heardAt(); }   // (the gate is shut at once by run(false), which may be over before this thread sees it)
      else if (stream && !play && runs) stop();
      int ms = play ? 100 : -1;
      if (stream && !play && active) { if (const double idle = now() - idleSince; idle < 1) ms = int((1 - idle) * 1000) + 1; else activate(false); }   // paused for a while: the device may sleep
      pollfd p{wake, POLLIN, 0}; poll(&p, 1, ms); uint64_t n; [[maybe_unused]] const auto got = ::read(wake, &n, 8);
    }
    close();
    if (loop) {
      pw_thread_loop_lock(loop); if (connection) { spa_hook_remove(&coreHook); pw_core_disconnect(connection); } if (context) pw_context_destroy(context); pw_thread_loop_unlock(loop);
      pw_thread_loop_stop(loop); pw_thread_loop_destroy(loop);
    }
  }
  bool dead = false;
};

SoundOut::SoundOut() : d(new Impl) { d->q = this; }
SoundOut::~SoundOut() {
  { std::lock_guard<std::mutex> g(d->lock); d->quit = true; }
  d->stir(); if (d->thread.joinable()) d->thread.join();
  ::close(d->wake);
}
void SoundOut::start() { if (!d->thread.joinable()) d->thread = std::thread([i = d.get()] { i->work(); }); }
void SoundOut::push(SoundPiece p) { if (!p.frames()) return; bool first; { std::lock_guard<std::mutex> g(d->lock); first = d->pieces.empty(); d->pieces.push_back(std::move(p)); } if (first) d->stir(); }
double SoundOut::held() const { std::lock_guard<std::mutex> g(d->lock); double s = 0; for (const auto& p : d->pieces) s += double(p.frames()) / p.rate; return d->pieces.empty() ? 0 : s - double(d->used) / d->pieces.front().rate; }
void SoundOut::clear() { { std::lock_guard<std::mutex> g(d->lock); d->pieces.clear(); d->used = 0; d->flush = true; } d->stir(); }
void SoundOut::run(bool on) { { std::lock_guard<std::mutex> g(d->lock); if (d->on == on) return; d->on = on; } if (!on) d->gate.store(false, std::memory_order_release); d->stir(); }
void SoundOut::setVolume(double gain, bool muted) { std::lock_guard<std::mutex> g(d->lock); d->gain = muted ? 0.f : float(gain); }
void SoundOut::setSpeed(double s) { std::lock_guard<std::mutex> g(d->lock); d->speed = s; }
void SoundOut::changeDevice() { { std::lock_guard<std::mutex> g(d->lock); d->again = true; } d->stir(); }
void SoundOut::loseDevice(bool on) { { std::lock_guard<std::mutex> g(d->lock); d->none = on; d->again = true; } d->stir(); }
SoundOut::Stats SoundOut::stats() const { std::lock_guard<std::mutex> g(d->lock); return d->st; }
