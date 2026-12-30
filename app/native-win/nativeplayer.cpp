#include "nativeplayer.h"
#include "d3d11video.h"
#include "screen.h"
#include "sound.h"
#include <algorithm>
#include <chrono>
#include <dwmapi.h>
#include <dxgi1_4.h>
extern "C" {
#include <libavutil/mastering_display_metadata.h>
}

namespace {
constexpr size_t kReady = 8;                 // pictures decoded ahead (4K: 12 MB each)
constexpr size_t kResume = 4;                // of them before it goes on after a wait
constexpr double kSoundAhead = 2, kSoundResume = 0.2;   // the same for the sound, in seconds
constexpr double kRefill = 3;                // seconds to have read before going on, when it was the network that ran dry
constexpr double kBehind = 1;                // seconds the picture may be behind, decoding being slow, before the sound waits for it
double now() {
  static const double f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return 1.0 / double(q.QuadPart); }();
  LARGE_INTEGER c; QueryPerformanceCounter(&c); return double(c.QuadPart) * f;
}
// When what is presented now can be on the screen: the refresh after the next, as Windows puts the layers together in between.
double nextShown(double t, double& period) {
  DWM_TIMING_INFO i{}; i.cbSize = sizeof i;
  LARGE_INTEGER q; QueryPerformanceFrequency(&q);
  period = 1.0 / 60;
  if (FAILED(DwmGetCompositionTimingInfo(nullptr, &i)) || !i.qpcRefreshPeriod) return t + period;
  period = double(i.qpcRefreshPeriod) / double(q.QuadPart);
  const double v = double(i.qpcVBlank) / double(q.QuadPart);
  return v + (std::floor((t - v) / period) + 2) * period;
}
// How bright an HDR file says it gets: its brightest pixel, else the screen it was made on; 0: it does not say.
double peakOf(const AVCodecParameters* p) {
  if (const AVPacketSideData* s = av_packet_side_data_get(p->coded_side_data, p->nb_coded_side_data, AV_PKT_DATA_CONTENT_LIGHT_LEVEL)) if (const auto* c = reinterpret_cast<const AVContentLightMetadata*>(s->data); c->MaxCLL) return c->MaxCLL;
  if (const AVPacketSideData* s = av_packet_side_data_get(p->coded_side_data, p->nb_coded_side_data, AV_PKT_DATA_MASTERING_DISPLAY_METADATA)) if (const auto* m = reinterpret_cast<const AVMasteringDisplayMetadata*>(s->data); m->has_luminance) return av_q2d(m->max_luminance);
  return 0;
}
}

struct NativePlayer::Impl {
  NativePlayer* q = nullptr; SoundOut sound;   // (its lock is taken with ours held, never the other way round)
  HANDLE ready = nullptr, wake = CreateEventW(nullptr, FALSE, FALSE, nullptr), timer = nullptr;
  std::thread shower, pictures, sounds;

  mutable std::mutex lock; std::condition_variable room;   // all below
  std::shared_ptr<D3D11Video> video; Com<IDXGISwapChain2> chain; bool lost = false;   // the card's; made by the showing thread
  bool quit = false, stop = false;                         // the player; this file
  std::string err; double length = 0, frame = 1.0 / 30;
  std::deque<std::shared_ptr<CardPicture>> queue; std::shared_ptr<CardPicture> current;
  int gen = 0; double target = 0;                          // each seek
  bool isOpen = false, isPaused = false, isWaiting = false, isStarted = false, isEnded = false, loop = false, refill = false, live = false;
  bool fresh = false;                                      // the next picture is shown at once: the first after opening or seeking
  bool vall = false, aall = false; double vend = 0, aend = 0;   // all: no more will come; end: how far there is something to show, or hear
  double at = 0, since = 0, speed = 1; bool runs = false;  // the clock: `at` seconds, plus the time since, at this speed, if it runs
  double wanted = 1, wantedAt = 0;                         // the speed asked for: taken when it is heard, or soon where there is no sound
  double refresh = 1.0 / 60;                               // of the screen, in seconds
  bool redraw = false, seen = false; int width = 0, height = 0; void* monitor = nullptr;
  Feed vin, ain; Stats st; bool software = false;

  double clock(double t) const { return runs ? at + std::max(0.0, t - since) * speed : at; }
  void go(double t) { since = t; runs = true; st.syncWorst = 0; sound.run(true); }
  void hold(double t) { at = clock(t); runs = false; sound.run(false); }
  void tell() { if (q->changed) q->changed(); }
  void seekTo(double t) {
    gen++; target = at = vend = aend = t; runs = false; isWaiting = fresh = true; isEnded = vall = aall = refill = false; queue.clear();
    sound.run(false); sound.clear(); room.notify_all(); SetEvent(wake);
  }
  void setSpeed(double t, double s) { if (runs) { at = clock(t); since = std::max(since, t); } speed = s; }
  // The sound's time: small differences are taken in little by little, so that the picture does not jump.
  void heard(double t, double media, double heardSpeed) {
    std::lock_guard<std::mutex> g(lock);
    if (!runs) return;
    if (heardSpeed != speed) { setSpeed(t, heardSpeed); SetEvent(wake); }
    const double off = media - (at + (t - since) * speed), a = std::abs(off) * 1000;
    st.syncMs = st.syncMs * 0.95 + a * 0.05;
    if (a > 40) { at += off; st.corrected++; SetEvent(wake); } else { at += off * 0.05; if (t > since + 1) st.syncWorst = std::max(st.syncWorst, a); }
  }
  double buffered(double t) const { double b = 1e9; if (vin) b = vin.all() ? 1e9 : vin.end() - t; if (ain) b = std::min(b, ain.all() ? 1e9 : ain.end() - t); return b; }

  // ---- showing: one thread, for as long as the player lives
  bool make() {   // the card's part: at first, and again when the driver has started again
    auto v = std::make_shared<D3D11Video>(); std::string why; Com<IDXGISwapChain2> s2; HANDLE h = nullptr;
    if (v->open(why)) {
      Com<IDXGIDevice> dx; Com<IDXGIAdapter> ad; Com<IDXGIFactory2> f; Com<IDXGISwapChain1> c; v->device()->QueryInterface(IID_PPV_ARGS(&dx)); dx->GetAdapter(&ad); ad->GetParent(IID_PPV_ARGS(&f));
      DXGI_SWAP_CHAIN_DESC1 s{}; s.Width = s.Height = 16; s.Format = DXGI_FORMAT_B8G8R8A8_UNORM; s.SampleDesc.Count = 1; s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; s.BufferCount = 3;
      s.Scaling = DXGI_SCALING_STRETCH; s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; s.AlphaMode = DXGI_ALPHA_MODE_IGNORE; s.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
      if (SUCCEEDED(f->CreateSwapChainForComposition(v->device(), &s, nullptr, &c)) && SUCCEEDED(c.As(&s2))) { s2->SetMaximumFrameLatency(2); h = s2->GetFrameLatencyWaitableObject(); }
      else why = "no swap chain for the picture";
    }
    if (!why.empty()) { playerSay("player: %s", why.c_str()); return false; }
    if (ready) CloseHandle(ready);
    ready = h;
    { std::lock_guard<std::mutex> g(lock); video = v; chain = s2; redraw = true; noGlow = false; st.devices++; room.notify_all(); }
    return true;
  }
  bool noGlow = false, glows = false;   // the showing thread's: Windows does not take HDR pictures; the swap chain is for them now
  bool present(D3D11Video& v, IDXGISwapChain2* to, int w, int h, const CardPicture* c, void* screen) {   // false: the card is lost
    DXGI_SWAP_CHAIN_DESC1 s; to->GetDesc1(&s); glows = s.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
    const bool hdr = c && c->picture.hdr(); const ScreenLight light = hdr ? screenLight(screen) : ScreenLight{};
    const bool glow = c ? hdr && light.hdr && !noGlow : glows;
    if (glow != glows) {
      // PQ in BT.2020 for an HDR picture on a screen that takes it, else as ordinary windows are.
      Com<IDXGISwapChain3> c3; to->QueryInterface(IID_PPV_ARGS(&c3));
      const auto turn = [&](bool on) { return c3 && SUCCEEDED(to->ResizeBuffers(0, UINT(w), UINT(h), on ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM, s.Flags)) && SUCCEEDED(c3->SetColorSpace1(on ? DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709)); };
      if (turn(glow)) glows = glow; else if (glow) { noGlow = true; turn(false); }
      if (glow) playerSay(glows ? "player: shown as HDR, up to %.0f cd/m2" : "player: Windows does not take the HDR picture; fitted to an ordinary screen (%.0f cd/m2)", light.peak);
    } else if (int(s.Width) != w || int(s.Height) != h) to->ResizeBuffers(0, UINT(w), UINT(h), DXGI_FORMAT_UNKNOWN, s.Flags);
    Com<ID3D11Texture2D> b; Com<ID3D11RenderTargetView> r;
    if (FAILED(to->GetBuffer(0, IID_PPV_ARGS(&b))) || FAILED(v.device()->CreateRenderTargetView(b.Get(), nullptr, &r))) return !v.lost();
    v.draw(r.Get(), w, h, c, glows ? (hdr ? light.peak : 1000) : 0);
    return SUCCEEDED(to->Present(1, 0));
  }
  void pause(double seconds) {   // until then, or until something changes
    LARGE_INTEGER t; t.QuadPart = -LONGLONG(std::max(seconds, 0.0002) * 1e7); SetWaitableTimer(timer, &t, 0, nullptr, nullptr, FALSE);
    HANDLE h[2] = {wake, timer}; WaitForMultipleObjects(2, h, FALSE, INFINITE);
  }
  // What there is to show at `on`, and what becomes of the clock. next: seconds until there is something new.
  bool advance(double t, double on, double period, double& next, bool& news) {
    bool draw = false; const bool v = bool(vin), a = bool(ain);
    if (isWaiting) {
      if (fresh && v && !queue.empty()) {
        current = std::move(queue.front()); queue.pop_front(); fresh = false; st.shown++; draw = true; room.notify_all();
        if (const double first = current->picture.pts; first > at + 0.25) at = first;   // (the file begins later)
        news = !isStarted; isStarted = true;
      }
      if (fresh && (!v || vall)) fresh = false;
      const bool pictureReady = !v || (!fresh && (queue.size() >= kResume || vall)), soundReady = !a || aall || aend - at >= kSoundResume;
      if (pictureReady && soundReady && !(refill && buffered(at) < kRefill)) { isWaiting = refill = false; isStarted = news = true; if (!isPaused) go(on); }
    }
    if (speed != wanted && (!a || t > wantedAt + 0.3)) setSpeed(t, wanted);
    if (!runs) return draw;
    const double pos = clock(on); int passed = 0; refresh = period;
    while (!queue.empty() && queue.front()->picture.pts <= pos + period / 4 * speed) { current = std::move(queue.front()); queue.pop_front(); passed++; }
    if (passed) {
      const int could = shownAt > 0 ? int(std::llround((on - shownAt) / period)) : 1;   // as many as the screen had room for
      room.notify_all(); st.shown++; st.late += std::max(0, std::min(passed, could) - 1); draw = true; if (seen && shownAt > 0) st.refreshes += could; shownAt = on;
    }
    if (!queue.empty()) next = std::min(next, (queue.front()->picture.pts - pos) / speed - period / 2);
    const double heardTo = clock(t);
    const bool noPicture = v && !vall && queue.empty() && pos > vend + frame / 2, noSound = a && !aall && heardTo > aend - 0.02;
    if (noPicture || noSound) {
      const bool data = (noPicture && !vin.all() && vin.end() - pos < 0.1) || (noSound && !ain.all() && ain.end() - heardTo < 0.1);
      if (data || noSound || pos > vend + kBehind) {
        playerSay("player: waits at %.2f s, %s: pictures until %.2f s, sound until %.2f s", heardTo, data ? "more has to arrive" : "decoding is behind", vend, aend);
        hold(t); isWaiting = news = true; refill = data; st.stalls++; shownAt = 0;
      }
    } else if ((!v || (vall && queue.empty())) && (!a || aall) && heardTo >= std::max(v ? vend : 0, a ? aend : 0) - 0.02) {
      hold(t); news = true; shownAt = 0;
      if ((v && vin.broken()) || (a && ain.broken())) err = "the connection was lost";
      else if (loop && !live) seekTo(0);
      else isEnded = isPaused = true;
    }
    return draw;
  }
  double shownAt = 0;   // when the last picture went to the screen, for counting refreshes
  void show() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    timer = CreateWaitableTimerExW(nullptr, nullptr, 2 /* high resolution, Windows 10 1803 */, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    if (!make()) { { std::lock_guard<std::mutex> g(lock); err = "no graphics"; room.notify_all(); } tell(); return; }
    tell();
    bool mayPresent = false; std::unique_lock<std::mutex> g(lock);
    while (!quit) {
      if (lost) {
        // All that is on the card is gone: opened anew, and on from the same place.
        playerSay("player: the graphics card has to be opened again");
        lost = false; chain.Reset(); video.reset(); current = nullptr; const double t = now(); hold(t); if (isOpen) { const bool end = isEnded; seekTo(at); isPaused = isPaused || end; }
        g.unlock(); tell(); bool ok = false;
        for (int i = 0; i < 20 && !(ok = make()); i++) Sleep(250);   // the driver can take a moment
        g.lock(); mayPresent = false;
        if (!ok) { err = "the graphics card stopped"; room.notify_all(); }
        g.unlock(); tell(); g.lock(); if (!ok) return; continue;
      }
      if (seen && !mayPresent) { g.unlock(); WaitForSingleObject(ready, 100); g.lock(); mayPresent = true; continue; }
      double period, next = 0.1; const double t = now(), on = nextShown(t, period);
      bool news = false, draw = false;
      if (isOpen && err.empty()) draw = advance(t, on, period, next, news); else next = 60;
      if (isPaused && !isWaiting) next = 60;
      draw = (draw || redraw) && seen && width > 0 && height > 0;
      if (draw) {
        redraw = false; const int w = width, h = height; const auto c = current; const auto v = video; const auto to = chain; void* const on1 = monitor;
        g.unlock(); if (news) tell();
        const bool ok = present(*v, to.Get(), w, h, c.get(), on1); mayPresent = false;
        g.lock(); st.glows = glows; if (!ok) lost = true;
        continue;
      }
      g.unlock(); if (news) tell(); pause(next); g.lock();
    }
  }

  // ---- pictures: a thread for each file
  void fail(const std::string& why) { { std::lock_guard<std::mutex> g(lock); if (stop || !err.empty()) return; err = why; hold(now()); isWaiting = false; } tell(); }
  double peak = 0;    // the file's, for its HDR pictures
  double kept = -1;   // the last picture taken to the card since the seek; the pictures' thread only
  bool push(Picture p, D3D11Video& to, int mine) {
    const int w = p.width, h = p.height; const double pts = p.pts; const bool hdr = p.hdr(); p.peak = peak;
    { std::lock_guard<std::mutex> g(lock); if (stop || gen != mine) return true; if (runs && pts < clock(now()) - frame) { st.late++; vend = pts + frame; return true; }   // too late to be shown
      if (speed > 1 && kept >= 0 && pts < kept + refresh * speed - frame * 0.75) { vend = pts + frame; return true; } }   // more than the screen can show
    kept = pts;
    const double t = now(); auto c = to.bring(std::move(p)); const double ms = (now() - t) * 1000;
    std::lock_guard<std::mutex> g(lock);
    if (stop || gen != mine) return true;
    if (!c) { st.failed++; return false; }
    st.width = w; st.height = h; st.hdr = hdr; st.bringMs = st.bringMs > 0 ? st.bringMs * 0.95 + ms * 0.05 : ms;
    queue.push_back(std::move(c)); vend = pts + frame; SetEvent(wake); return true;
  }
  void decodePictures() {
    std::string why;
    if (!vin.open(why)) { fail(why); return; }
    AVStream* s = vin.st(); std::shared_ptr<D3D11Video> card; bool soft; int mine = -1; double from = 0, last = 0;
    std::unique_lock<std::mutex> g(lock);
    if (vin.r->ic->duration > 0) length = double(vin.r->ic->duration) / AV_TIME_BASE;
    if (const AVRational r = s->avg_frame_rate.num ? s->avg_frame_rate : s->r_frame_rate; r.num && r.den) frame = av_q2d(av_inv_q(r));
    st.codec = s->codecpar->codec_id == AV_CODEC_ID_VP9 ? "VP9" : s->codecpar->codec_id == AV_CODEC_ID_H264 ? "H.264" : s->codecpar->codec_id == AV_CODEC_ID_AV1 ? "AV1" : "?";
    soft = software; peak = peakOf(s->codecpar);
    std::unique_ptr<VideoDecoder> dec; std::deque<AVPacket*> packets; Picture before; bool any = false, bad = false, waitKey = live;   // waitKey: a broadcast is joined, and joined again, at a key picture
    const VideoDecoder::Show got = [&](Picture p) {
      if (p.pts < from - 0.001) { before = std::move(p); return; }   // before the time sought: only decoded
      before = {}; last = p.pts; any = true; if (!push(std::move(p), *card, mine)) bad = true;
    };
    int decoded = 0, failed = 0;   // by decoders no longer used
    auto count = [&] { if (dec) { st.decoded = decoded + dec->decoded; st.failed = failed + dec->failed; st.hardware = dec->hardware(); } };
    while (!stop) {
      if (mine != gen) {
        const bool first = mine < 0; mine = gen; from = last = target; any = bad = false; kept = -1; waitKey = live;
        room.wait(g, [&] { return stop || !err.empty() || video; });
        if (stop || !err.empty()) break;
        const bool other = card != video; card = video; const bool move = !first || from > 0;
        if (other) { if (dec) { decoded += dec->decoded; failed += dec->failed; } }
        g.unlock(); before = {}; drop(packets);
        if (other) dec = makeVideoDecoder(s->codecpar, s->time_base, soft ? nullptr : card->hardware(), why); else dec->reset();
        if (move) vin.seek(from);
        if (!dec) { fail(why); g.lock(); break; }
        g.lock(); count(); continue;
      }
      if (vall || queue.size() >= kReady) { room.wait(g); continue; }
      g.unlock();
      const bool end = vin.take(packets, 8);
      if (packets.empty()) {
        if (end) { dec->drain(got); if (!any && before.width) { Picture p = std::move(before); before = {}; push(std::move(p), *card, mine); } }   // sought past the last: that one
        g.lock();
        if (end) { if (mine == gen) vall = true; SetEvent(wake); } else room.wait_for(g, std::chrono::milliseconds(10));
        continue;
      }
      AVPacket* p = packets.front(); packets.pop_front();
      if (waitKey && !(p->flags & AV_PKT_FLAG_KEY)) { av_packet_free(&p); g.lock(); continue; }
      waitKey = false;
      if (live && !packets.empty()) if (const double d = vin.time(packets.front()->dts) - vin.time(p->dts); d > 0.005 && d < 0.5) { g.lock(); frame = d; g.unlock(); }   // (it does not say how many a second)
      const auto r = dec->decode(p, got); av_packet_free(&p);
      if ((bad || r != VideoDecoder::Ok) && card->lost()) { g.lock(); if (mine == gen) { lost = true; SetEvent(wake); room.wait(g, [&] { return stop || mine != gen || !err.empty(); }); if (!err.empty()) break; } continue; }
      if (r == VideoDecoder::UseSoftware) {
        playerSay("player: the card cannot decode this %s; in software from %.1f s", st.codec, last);
        decoded += dec->decoded; failed += dec->failed; soft = true;
        dec = makeVideoDecoder(s->codecpar, s->time_base, nullptr, why);
        if (!dec) { fail(why); g.lock(); break; }
        before = {}; if (any) from = last + frame / 2;
        if (live) waitKey = true; else { drop(packets); vin.seek(from); }
      }
      g.lock(); count();
    }
    g.unlock(); before = {}; drop(packets);
  }

  // ---- sound: the same
  void decodeSound() {
    std::string why;
    if (!ain.open(why)) { fail(why); return; }
    const AVCodecParameters* par = ain.st()->codecpar; const AVCodec* c = avcodec_find_decoder(par->codec_id);
    AVCodecContext* x = c ? avcodec_alloc_context3(c) : nullptr;
    if (x) { avcodec_parameters_to_context(x, par); x->pkt_timebase = ain.st()->time_base; }
    if (!x || avcodec_open2(x, c, nullptr) < 0) { avcodec_free_context(&x); fail(std::string("sound: no decoder for ") + avcodec_get_name(par->codec_id)); return; }
    AVFrame* f = av_frame_alloc(); std::deque<AVPacket*> packets; int mine = -1, hz = 0, heardChannels = 0; double from = 0; int64_t next = -1;   // next: the sample the next piece begins at
    const auto take = [&] {
      while (avcodec_receive_frame(x, f) >= 0) {
        const int n = f->nb_samples, ch = f->ch_layout.nb_channels; const bool planar = f->format == AV_SAMPLE_FMT_FLTP;
        if (n <= 0 || (!planar && f->format != AV_SAMPLE_FMT_FLT)) continue;
        const bool timed = f->best_effort_timestamp != AV_NOPTS_VALUE; bool gap = false;
        if (!timed && next < 0) continue;
        const int64_t t = timed ? std::llround(ain.time(f->best_effort_timestamp) * f->sample_rate) : next;
        if (next < 0 || hz != f->sample_rate) next = t; else if (std::llabs(t - next) > f->sample_rate / 50) { next = t; gap = true; }   // the file's times are rounded: samples are counted instead
        hz = f->sample_rate; heardChannels = ch; SoundPiece p; p.at = double(next) / hz; p.rate = hz; p.channels = ch; next += n; const double end = double(next) / hz;
        if (end <= from) continue;
        p.samples.resize(size_t(n) * size_t(ch));
        if (planar) for (int k = 0; k < ch; k++) { const float* s = reinterpret_cast<const float*>(f->extended_data[k]); for (int i = 0; i < n; i++) p.samples[size_t(i * ch + k)] = s[i]; }
        else memcpy(p.samples.data(), f->data[0], p.samples.size() * 4);
        std::lock_guard<std::mutex> g(lock);
        if (stop || gen != mine) continue;
        sound.push(std::move(p)); aend = end; st.soundGaps += gap; if (isWaiting) SetEvent(wake);
      }
    };
    std::unique_lock<std::mutex> g(lock);
    if (!vin && ain.r->ic->duration > 0) length = double(ain.r->ic->duration) / AV_TIME_BASE;
    while (!stop && err.empty()) {
      if (mine != gen) {
        const bool move = mine >= 0 || target > 0; mine = gen; from = target; g.unlock();
        avcodec_flush_buffers(x); drop(packets); next = -1; if (move) ain.seek(std::max(0.0, from - 0.08));   // Opus needs 80 ms to settle
        g.lock(); continue;
      }
      if (aall || aend - clock(now()) > kSoundAhead) { room.wait_for(g, std::chrono::milliseconds(aall ? 1000 : 50)); continue; }
      g.unlock();
      const bool end = ain.take(packets, 4);
      if (packets.empty()) {
        if (end) { avcodec_send_packet(x, nullptr); take(); }
        g.lock();
        // (A little silence after the end: at another speed the sound's last moments come out only when more follows.)
        if (end) { if (mine == gen && !aall) { if (hz) { SoundPiece q; q.at = aend; q.rate = hz; q.channels = heardChannels; q.samples.resize(size_t(hz / 5 * heardChannels)); sound.push(std::move(q)); } aall = true; } SetEvent(wake); } else room.wait_for(g, std::chrono::milliseconds(10));
        continue;
      }
      AVPacket* p = packets.front(); packets.pop_front();
      avcodec_send_packet(x, p); av_packet_free(&p); take(); g.lock();
    }
    g.unlock(); drop(packets); av_frame_free(&f); avcodec_free_context(&x);
  }
};

NativePlayer::NativePlayer() : d(new Impl) {
  Impl* i = d.get(); i->q = this;
  i->sound.clock = [i](double t) { std::lock_guard<std::mutex> g(i->lock); return i->clock(t); };
  i->sound.heard = [i](double t, double media, double speed) { i->heard(t, media, speed); };
  i->sound.low = [i] { i->room.notify_all(); };
}
NativePlayer::~NativePlayer() {
  close();
  { std::lock_guard<std::mutex> g(d->lock); d->quit = true; }
  SetEvent(d->wake); if (d->shower.joinable()) d->shower.join();
  for (HANDLE h : {d->ready, d->wake, d->timer}) if (h) CloseHandle(h);
}
void NativePlayer::open(std::unique_ptr<ByteSource> v, std::unique_ptr<ByteSource> a, double start, bool paused, bool keepPicture) {
  begin(start, paused, keepPicture, [&] {
    d->live = false;
    if (v) d->vin = {std::make_shared<Reader>(std::move(v), true, false, 64 << 20), 0};
    if (a) d->ain = {std::make_shared<Reader>(std::move(a), false, true, 8 << 20), 1};
  });
}
void NativePlayer::openLive(std::unique_ptr<ByteSource> both, bool paused) {
  begin(0, paused, false, [&] { const auto r = std::make_shared<Reader>(std::move(both), true, true, 64 << 20, true); d->vin = {r, 0}; d->ain = {r, 1}; d->live = true; d->frame = 1.0 / 30; });
}
void NativePlayer::begin(double start, bool paused, bool keepPicture, std::function<void()> feeds) {
  close(keepPicture);
  Impl* i = d.get(); bool picture, sound;
  {
    std::lock_guard<std::mutex> g(i->lock); const int devices = i->st.devices;
    if (i->video || !i->shower.joinable()) i->err.clear();   // (without a graphics card it stays as it is)
    i->length = 0; i->stop = i->isStarted = false; i->isOpen = true; i->isPaused = paused; i->software = software; i->st = {}; i->st.devices = devices;
    feeds(); picture = bool(i->vin); sound = bool(i->ain);
    i->seekTo(std::max(0.0, start));
  }
  // The first video starts the player's own threads: a tab without one costs nothing.
  if (!i->shower.joinable()) i->shower = std::thread([i] { i->show(); });
  if (sound) i->sound.start();
  if (picture) i->pictures = std::thread([i] { i->decodePictures(); });
  if (sound) i->sounds = std::thread([i] { i->decodeSound(); });
  if (changed) changed();
}
void NativePlayer::close(bool keepPicture) {
  { std::lock_guard<std::mutex> g(d->lock); d->stop = true; if (d->vin) d->vin.r->cancel(); if (d->ain) d->ain.r->cancel(); d->room.notify_all(); }
  if (d->pictures.joinable()) d->pictures.join();
  if (d->sounds.joinable()) d->sounds.join();
  {
    std::lock_guard<std::mutex> g(d->lock);
    d->queue.clear(); d->vin = d->ain = {}; d->isOpen = d->isWaiting = d->runs = false; d->sound.run(false); d->sound.clear();
    if (!keepPicture) { d->current = nullptr; d->redraw = true; }
  }
  SetEvent(d->wake);
}
void NativePlayer::setPaused(bool on) {
  {
    std::lock_guard<std::mutex> g(d->lock); if (!d->isOpen || d->isPaused == on || (d->live && d->isEnded)) return;
    d->isPaused = on;
    if (!on && d->isEnded) d->seekTo(0);
    else if (!d->isWaiting) { if (on) d->hold(now()); else d->go(now()); }
    d->shownAt = 0;
  }
  SetEvent(d->wake); if (changed) changed();
}
void NativePlayer::seek(double s) {
  { std::lock_guard<std::mutex> g(d->lock); if (!d->isOpen || d->live) return; d->seekTo(std::max(0.0, d->length > 0 ? std::min(s, d->length - 0.1) : s)); d->shownAt = 0; }
  if (changed) changed();
}
void NativePlayer::step(int direction) {
  setPaused(true); double to;
  { std::lock_guard<std::mutex> g(d->lock); if (!d->isOpen || d->live || !d->vin || d->isWaiting || !d->current) return; to = d->current->picture.pts + direction * d->frame; }   // (waiting: still at the last step)
  seek(to);
}
void NativePlayer::setVolume(double v, bool muted) { d->sound.setVolume(v, muted); }
void NativePlayer::setSpeed(double s) {
  { std::lock_guard<std::mutex> g(d->lock); if (s == d->wanted || s < 0.25 || s > 2) return; d->wanted = s; d->wantedAt = now(); d->sound.setSpeed(s); if (!d->runs) d->speed = s; }
  SetEvent(d->wake);
}
void NativePlayer::setLoop(bool on) { std::lock_guard<std::mutex> g(d->lock); d->loop = on; }
bool NativePlayer::isOpen() const { std::lock_guard<std::mutex> g(d->lock); return d->isOpen; }
double NativePlayer::position() const { std::lock_guard<std::mutex> g(d->lock); return d->isOpen ? d->clock(now()) : 0; }
double NativePlayer::duration() const { std::lock_guard<std::mutex> g(d->lock); return d->length; }
bool NativePlayer::paused() const { std::lock_guard<std::mutex> g(d->lock); return d->isPaused; }
bool NativePlayer::waiting() const { std::lock_guard<std::mutex> g(d->lock); return d->isWaiting; }
bool NativePlayer::started() const { std::lock_guard<std::mutex> g(d->lock); return d->isStarted; }
bool NativePlayer::ended() const { std::lock_guard<std::mutex> g(d->lock); return d->isEnded; }
std::string NativePlayer::error() const { std::lock_guard<std::mutex> g(d->lock); return d->err; }
NativePlayer::Stats NativePlayer::stats() const {
  std::lock_guard<std::mutex> g(d->lock); Stats s = d->st; const double t = d->clock(now());
  s.drawMs = d->video ? d->video->drawMs() : 0; s.queued = int(d->queue.size()); s.sound = d->sound.stats().device;
  if (!d->isOpen) return s;
  double b = 1e9; if (d->vin) b = d->vin.end() - t; if (d->ain) { b = std::min(b, d->ain.end() - t); s.soundAhead = d->aend - t; }
  s.buffered = std::max(0.0, b); s.dry = d->isWaiting && (d->refill || d->buffered(t) < 0.5);
  return s;
}
void NativePlayer::loseCard() { { std::lock_guard<std::mutex> g(d->lock); if (d->video) d->lost = true; } SetEvent(d->wake); }
SoundOut& NativePlayer::sound() { return d->sound; }
void* NativePlayer::swapChain() const { std::lock_guard<std::mutex> g(d->lock); IUnknown* c = d->chain.Get(); if (c) c->AddRef(); return c; }
void NativePlayer::setArea(int w, int h, bool seen, void* monitor) {
  { std::lock_guard<std::mutex> g(d->lock); if (d->width == w && d->height == h && d->seen == seen && d->monitor == monitor) return; d->monitor = monitor; d->width = w; d->height = h; d->seen = seen; d->redraw = true; }
  SetEvent(d->wake);
}
