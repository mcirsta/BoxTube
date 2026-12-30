// The device's position (heardAt) and which of Windows' notices mean that another device is to be opened (Changes) are taken
// from mpv 0.42's audio/out/ao_wasapi.c and ao_wasapi_changenotify.c, changed: Copyright (c) the mpv developers, original
// author Jonathan Yong <10walls@gmail.com>, GNU Lesser General Public License 2.1 or later.
#include "sound.h"
#include "../player/reader.h"
#include "../player/tempo.h"
#include <algorithm>
#include <deque>
#include <mutex>
#include <thread>
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <initguid.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <wrl/client.h>
template <class T> using Com = Microsoft::WRL::ComPtr<T>;

namespace {
constexpr REFERENCE_TIME kBuffer = 600000;   // 60 ms, in 100 ns
double now() { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return double(c.QuadPart) / double(f.QuadPart); }

// Tells of what happens to the device in use, and of another default one.
struct Changes : IMMNotificationClient {
  std::mutex lock; std::wstring device; std::function<void()> changed; std::atomic<ULONG> refs{1};
  void tell(LPCWSTR id, bool ifSame) { bool same; { std::lock_guard<std::mutex> g(lock); same = id && device == id; } if (same == ifSame) changed(); }
  STDMETHODIMP QueryInterface(REFIID r, void** o) override { if (r == __uuidof(IUnknown) || r == __uuidof(IMMNotificationClient)) { *o = this; AddRef(); return S_OK; } *o = nullptr; return E_NOINTERFACE; }
  STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
  STDMETHODIMP_(ULONG) Release() override { const ULONG n = --refs; if (!n) delete this; return n; }
  STDMETHODIMP OnDeviceStateChanged(LPCWSTR id, DWORD s) override { if (s & (DEVICE_STATE_DISABLED | DEVICE_STATE_NOTPRESENT | DEVICE_STATE_UNPLUGGED)) tell(id, true); return S_OK; }
  STDMETHODIMP OnDeviceAdded(LPCWSTR) override { return S_OK; }
  STDMETHODIMP OnDeviceRemoved(LPCWSTR id) override { tell(id, true); return S_OK; }
  STDMETHODIMP OnDefaultDeviceChanged(EDataFlow f, ERole r, LPCWSTR id) override { if (f != eCapture && r == eMultimedia) tell(id, false); return S_OK; }
  STDMETHODIMP OnPropertyValueChanged(LPCWSTR id, const PROPERTYKEY k) override { if (IsEqualPropertyKey(k, PKEY_AudioEngine_DeviceFormat)) tell(id, true); return S_OK; }
 protected:
  virtual ~Changes() = default;
};
}

struct SoundOut::Impl {
  SoundOut* q; std::thread thread;
  HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr), room = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  mutable std::mutex lock;   // all of these
  std::deque<SoundPiece> pieces; int used = 0;   // used: frames of the first already given
  bool quit = false, on = false, flush = false, again = false, none = false; float gain = 1; double speed = 1; Stats st;

  // The output's thread only.
  Com<IMMDeviceEnumerator> devices; Changes* changes = nullptr;
  Com<IAudioClient> client; Com<IAudioRenderClient> render; Com<IAudioClock> position;
  UINT64 hz = 0; UINT32 size = 0; int rate = 0, channels = 0; float last = 1;
  bool filled = false, runs = false; UINT64 written = 0;   // filled: something was written since the last reset
  struct Mark { UINT64 frame; double media, speed; }; std::deque<Mark> marks;   // from this frame on, the sound is of that time, and goes on at that speed
  Tempo tempo; bool stretching = false;   // the sound goes through it: at another speed, and until it is empty again
  double retryAt = 0;

  void close() { if (client && runs) client->Stop(); position.Reset(); render.Reset(); client.Reset(); filled = runs = stretching = false; written = 0; marks.clear(); std::lock_guard<std::mutex> g(lock); st.device = false; }
  void reset() { stretching = false; if (!client) return; if (runs) client->Stop(); runs = false; if (filled) client->Reset(); filled = false; written = 0; marks.clear(); }

  bool open(int r, int ch) {
    close();
    { std::lock_guard<std::mutex> g(lock); if (none) return false; }
    Com<IMMDevice> dev; LPWSTR id = nullptr;
    HRESULT hr = devices ? devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &dev) : E_FAIL;
    if (SUCCEEDED(hr) && SUCCEEDED(dev->GetId(&id))) { std::lock_guard<std::mutex> g(changes->lock); changes->device = id; CoTaskMemFree(id); }
    if (SUCCEEDED(hr)) hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()));
    WAVEFORMATEXTENSIBLE w{}; w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE; w.Format.nChannels = WORD(ch); w.Format.nSamplesPerSec = DWORD(r); w.Format.wBitsPerSample = 32;
    w.Format.nBlockAlign = WORD(4 * ch); w.Format.nAvgBytesPerSec = DWORD(r * 4 * ch); w.Format.cbSize = 22; w.Samples.wValidBitsPerSample = 32; w.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    w.dwChannelMask = ch == 1 ? KSAUDIO_SPEAKER_MONO : ch == 2 ? KSAUDIO_SPEAKER_STEREO : ch == 6 ? KSAUDIO_SPEAKER_5POINT1 : ch == 8 ? KSAUDIO_SPEAKER_7POINT1_SURROUND : 0;
    // Windows brings the sound to the device's own rate and number of speakers.
    if (SUCCEEDED(hr)) hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, kBuffer, 0, &w.Format, nullptr);
    if (SUCCEEDED(hr)) hr = client->SetEventHandle(room);
    if (SUCCEEDED(hr)) hr = client->GetBufferSize(&size);
    if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&render));
    if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&position));
    if (SUCCEEDED(hr)) hr = position->GetFrequency(&hz);
    if (FAILED(hr)) { if (!retryAt) playerSay("sound: no output (%08lx), the video goes on without", (unsigned long)hr); close(); return false; }
    rate = r; channels = ch; retryAt = 0;
    playerSay("sound: output opened, %d Hz, %d channels, buffer %.0f ms", r, ch, size * 1000.0 / r);
    std::lock_guard<std::mutex> g(lock); st.opened++; st.buffer = double(size) / r; st.device = true; return true;
  }

  // What is heard: the frame the device has come to, at the moment it says it was there.
  void heardAt() {
    UINT64 p = 0, at = 0;
    if (!runs || !filled || FAILED(position->GetPosition(&p, &at)) || !p || !hz) return;
    const UINT64 frame = std::min(written, p / hz * UINT64(rate) + p % hz * UINT64(rate) / hz);   // (without overflowing)
    while (marks.size() > 1 && marks[1].frame <= frame) marks.pop_front();
    if (marks.empty() || frame < marks[0].frame) return;
    const double t = double(at) / 1e7, late = now() - t;
    if (frame >= written || late < -0.001 || late > 0.2) return;   // run dry, or an answer that came too late to be used
    q->heard(t, marks[0].media + double(frame - marks[0].frame) / rate * marks[0].speed, marks[0].speed);
  }

  bool feed() {   // false: the device is gone
    UINT32 full = 0;
    if (FAILED(client->GetCurrentPadding(&full))) return false;
    UINT32 n = size - std::min(size, full);
    if (!n) return true;
    double join = -1;
    if (!filled) join = q->clock(now() + 0.02);   // the clock may be running already: from where it will be when this is heard
    std::unique_lock<std::mutex> g(lock);
    if (flush) return true;
    if (join >= 0) stretching = false;
    if (join >= 0) while (!pieces.empty()) {      // what is over by then is left out
      const SoundPiece& p = pieces.front(); const int skip = int(std::max(0.0, std::ceil((join - p.at) * p.rate - 0.5)));
      if (skip < p.frames()) { used = std::max(used, skip); break; }
      pieces.pop_front(); used = 0;
    }
    const double sp = speed;
    const auto more = [&] { return !pieces.empty() && pieces.front().rate == rate && pieces.front().channels == channels; };
    const auto time = [&] { return pieces.front().at + double(used) / rate; };
    const auto use = [&](int k) { used += k; if (used >= pieces.front().frames()) { pieces.pop_front(); used = 0; } };
    if (!more() && !stretching) return true;
    BYTE* b = nullptr;
    if (FAILED(render->GetBuffer(n, &b))) return false;
    float* o = reinterpret_cast<float*>(b); UINT32 done = 0;
    const auto mark = [&](double at) {   // where the time does not go on as it did
      const Mark* m = marks.empty() ? nullptr : &marks.back();
      if (!m || m->speed != sp || std::abs(m->media + double(written + done - m->frame) / rate * sp - at) > 0.002) marks.push_back({written + done, at, sp});
    };
    // Its own beginning is still to come: silence until then.
    if (const double silent = join >= 0 ? (time() - join) / sp : 0; silent > 0.001) {
      const UINT32 k = UINT32(std::min<double>(n, silent * rate)); mark(join); memset(o, 0, size_t(k) * size_t(channels) * 4); done = k;
    }
    while (done < n) {
      float* e = o + size_t(done) * size_t(channels); int k = 0;
      if (sp != 1 && !stretching) { if (!more()) break; tempo.begin(channels, rate, time()); stretching = true; }
      if (stretching) {
        for (int want; sp != 1 && (want = tempo.needed(sp)) > 0 && more();) {
          if (std::abs(time() - tempo.end()) > 0.02) tempo.begin(channels, rate, time());   // the file's time jumps
          want = std::min(want, pieces.front().frames() - used); tempo.add(pieces.front().samples.data() + size_t(used) * size_t(channels), want); use(want);
        }
        const double at = tempo.at(sp); k = tempo.take(e, int(n - done), sp);
        if (!k) { if (sp == 1) { stretching = false; if (more()) continue; } break; }
        mark(at);
      } else {
        if (!more()) break;
        k = std::min(pieces.front().frames() - used, int(n - done)); mark(time()); memcpy(e, pieces.front().samples.data() + size_t(used) * size_t(channels), size_t(k) * size_t(channels) * 4); use(k);
      }
      done += UINT32(k);
    }
    const float to = gain, step = (to - last) / float(std::max<UINT32>(done, 1)); float v = last;
    for (UINT32 i = 0; i < done; i++) { v += step; for (int c = 0; c < channels; c++) *o++ *= v; }
    if (done) last = to;
    const bool few = pieces.size() < 8; g.unlock();
    written += done; filled = filled || done;
    if (FAILED(render->ReleaseBuffer(done, 0))) return false;
    if (few) q->low();
    return true;
  }

  void work() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    DWORD task = 0; const HANDLE pro = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices));
    changes = new Changes; changes->changed = [this] { { std::lock_guard<std::mutex> g(lock); again = true; } SetEvent(wake); };
    if (devices) devices->RegisterEndpointNotificationCallback(changes);
    for (;;) {
      bool play, forget, other; int r = 0, ch = 0;
      {
        std::lock_guard<std::mutex> g(lock);
        if (quit) break;
        play = on; forget = flush; other = again; flush = again = false;
        if (!pieces.empty()) { r = pieces.front().rate; ch = pieces.front().channels; }
      }
      if (other) { playerSay("sound: the output changes"); close(); retryAt = 0; }
      if (forget) reset();
      if (play && r && (!client || r != rate || ch != channels) && now() >= retryAt) if (!open(r, ch)) retryAt = now() + 1;
      if (!client && play) {   // no output: what is over is let go, as if it had been heard
        const double t = q->clock(now()); bool few;
        { std::lock_guard<std::mutex> g(lock); while (!pieces.empty() && pieces.front().at + double(pieces.front().frames()) / pieces.front().rate < t) { pieces.pop_front(); used = 0; } few = pieces.size() < 8; }
        if (few) q->low();
      }
      if (client && play) {
        bool ok = feed();
        if (ok && !runs && filled) { ok = SUCCEEDED(client->Start()); runs = ok; }
        if (ok) heardAt(); else { playerSay("sound: the output is gone"); close(); continue; }
      } else if (client && runs) { client->Stop(); runs = false; }
      HANDLE h[2] = {wake, room}; WaitForMultipleObjects(2, h, FALSE, play ? 100 : INFINITE);
    }
    if (devices) devices->UnregisterEndpointNotificationCallback(changes);
    changes->Release(); close(); devices.Reset();
    if (pro) AvRevertMmThreadCharacteristics(pro);
    CoUninitialize();
  }
};

SoundOut::SoundOut() : d(new Impl) { d->q = this; }
SoundOut::~SoundOut() {
  { std::lock_guard<std::mutex> g(d->lock); d->quit = true; }
  SetEvent(d->wake); if (d->thread.joinable()) d->thread.join();
  CloseHandle(d->wake); CloseHandle(d->room);
}
void SoundOut::start() { if (!d->thread.joinable()) d->thread = std::thread([i = d.get()] { i->work(); }); }
void SoundOut::push(SoundPiece p) { if (!p.frames()) return; bool first; { std::lock_guard<std::mutex> g(d->lock); first = d->pieces.empty(); d->pieces.push_back(std::move(p)); } if (first) SetEvent(d->wake); }
double SoundOut::held() const { std::lock_guard<std::mutex> g(d->lock); double s = 0; for (const auto& p : d->pieces) s += double(p.frames()) / p.rate; return d->pieces.empty() ? 0 : s - double(d->used) / d->pieces.front().rate; }
void SoundOut::clear() { { std::lock_guard<std::mutex> g(d->lock); d->pieces.clear(); d->used = 0; d->flush = true; } SetEvent(d->wake); }
void SoundOut::run(bool on) { { std::lock_guard<std::mutex> g(d->lock); if (d->on == on) return; d->on = on; } SetEvent(d->wake); }
void SoundOut::setVolume(double gain, bool muted) { std::lock_guard<std::mutex> g(d->lock); d->gain = muted ? 0.f : float(gain); }
void SoundOut::setSpeed(double s) { std::lock_guard<std::mutex> g(d->lock); d->speed = s; }
void SoundOut::changeDevice() { { std::lock_guard<std::mutex> g(d->lock); d->again = true; } SetEvent(d->wake); }
void SoundOut::loseDevice(bool on) { { std::lock_guard<std::mutex> g(d->lock); d->none = on; d->again = true; } SetEvent(d->wake); }
SoundOut::Stats SoundOut::stats() const { std::lock_guard<std::mutex> g(d->lock); return d->st; }
