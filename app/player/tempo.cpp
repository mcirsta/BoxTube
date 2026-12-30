// See tempo.h, also for whose work this is.
#include "tempo.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#if defined(_M_X64) || defined(__SSE__)
#include <xmmintrin.h>
#define TEMPO_SSE
#endif

namespace {
constexpr double kWindow = 0.012, kSearch = 0.040;   // seconds
constexpr int kStep = 5, kExclude = 80;   // the search looks at every fifth place, then around the best; not where the last piece came from, which would buzz

float dot(const float* a, const float* b, int n) {
  float s = 0; int i = 0;
#ifdef TEMPO_SSE
  __m128 x = _mm_setzero_ps(), y = x;
  for (; i + 8 <= n; i += 8) { x = _mm_add_ps(x, _mm_mul_ps(_mm_loadu_ps(a + i), _mm_loadu_ps(b + i))); y = _mm_add_ps(y, _mm_mul_ps(_mm_loadu_ps(a + i + 4), _mm_loadu_ps(b + i + 4))); }
  alignas(16) float f[4]; _mm_store_ps(f, _mm_add_ps(x, y)); s = f[0] + f[1] + f[2] + f[3];
#endif
  for (; i < n; i++) s += a[i] * b[i];
  return s;
}
std::vector<float> hann(int n) { std::vector<float> w(size_t(n), 0.f); for (int i = 0; i < n; i++) w[size_t(i)] = 0.5f * (1 - std::cos(float(i) * 6.2831853f / float(n))); return w; }
}

void Tempo::begin(int ch, int hz, double at) {
  if (ch != channels || hz != rate) {
    channels = ch; rate = hz; candidates = int(kSearch * hz); window = int(kWindow * hz); window += window & 1; hop = window / 2;
    centre = candidates / 2 + hop - 1; searchSize = candidates + window - 1; overlap = hann(window); transition = hann(2 * window);
    const auto make = [&](size_t n) { return std::vector<std::vector<float>>(size_t(ch), std::vector<float>(n)); };
    in = make(0); out = make(size_t(window + hop)); optimal = make(size_t(window)); block = make(size_t(searchSize)); wanted = make(size_t(window));
  }
  for (auto& c : in) c.clear();
  frames = target = complete = 0; search = 0; started = false; outputTime = 0; base = at;
}

int Tempo::needed(double speed) const { return std::max({0, target + window - frames, searchAt(outputTime + hop * speed) + searchSize - frames}); }

void Tempo::add(const float* s, int n) {
  for (int c = 0; c < channels; c++) { auto& v = in[size_t(c)]; v.resize(size_t(frames + n)); for (int i = 0; i < n; i++) v[size_t(frames + i)] = s[i * channels + c]; }
  frames += n;
}

void Tempo::drop(int n) {
  if (n <= 0) return;
  for (auto& c : in) c.erase(c.begin(), c.begin() + n);
  frames -= n; target -= n; search -= n; outputTime -= n; base += double(n) / rate;
}

void Tempo::peek(int from, int n, std::vector<float>* to) const {   // (before the first sample: silence)
  const int quiet = std::min(n, std::max(0, -from));
  for (size_t c = 0; c < in.size(); c++) { std::fill_n(to[c].begin(), quiet, 0.f); std::copy_n(in[c].begin() + from + quiet, n - quiet, to[c].begin() + quiet); }
}

// The place in `block` that is most like `wanted`.
int Tempo::best() const {
  const int last = target - hop - search; const auto excluded = [&](int n) { return n >= last - kExclude && n <= last + kExclude; };
  // How alike: the channels' correlations, each by the energy of both.
  std::vector<float> own(size_t(channels), 0.f); std::vector<std::vector<float>> e(size_t(channels), std::vector<float>(size_t(candidates), 0.f));
  for (size_t c = 0; c < size_t(channels); c++) {
    own[c] = dot(wanted[c].data(), wanted[c].data(), window); const float* s = block[c].data(); double sum = dot(s, s, window); e[c][0] = float(sum);
    for (int n = 1; n < candidates; n++) { sum += double(s[n + window - 1]) * s[n + window - 1] - double(s[n - 1]) * s[n - 1]; e[c][size_t(n)] = float(std::max(0.0, sum)); }
  }
  const auto alike = [&](int n) { float s = 0; for (size_t c = 0; c < size_t(channels); c++) s += dot(wanted[c].data(), block[c].data() + n, window) * own[c] / std::sqrt(own[c] * e[c][size_t(n)] + 1e-12f); return s; };
  float s0 = alike(0), s1 = alike(std::min(kStep, candidates - 1)), top = s0; int at = 0;
  for (int n = 2 * kStep; n < candidates; n += kStep) {
    const float s2 = alike(n);
    if ((s1 > s0 && s1 >= s2) || (s1 >= s0 && s1 > s2)) {   // a hill: its top lies about here
      const float a = 0.5f * (s2 + s0) - s1, b = 0.5f * (s2 - s0), x = a == 0 ? 0 : -b / (2 * a), y = a * x * x + b * x + s1;
      const int k = n - kStep + int(std::floor(x * kStep + 0.5f));
      if (y > top && !excluded(k)) { at = k; top = y; }
    } else if (n + kStep >= candidates && s2 > top && !excluded(n)) { at = n; top = s2; }
    s0 = s1; s1 = s2;
  }
  float most = -FLT_MAX; int found = at;
  for (int n = std::max(0, at - kStep); n <= std::min(candidates - 1, at + kStep); n++) if (!excluded(n)) if (const float s = alike(n); s > most) { most = s; found = n; }
  return found;
}

bool Tempo::iterate(double speed) {
  if (needed(speed) > 0) return false;
  outputTime += hop * speed; search = searchAt(outputTime);
  drop(std::min(target, search));
  int from = target;   // the natural continuation, if it is near enough to the time wanted
  if (target >= search && target + window <= search + searchSize) peek(target, window, optimal.data());
  else {
    peek(target, window, wanted.data()); peek(search, searchSize, block.data());
    from = search + best(); peek(from, window, optimal.data());
    for (size_t c = 0; c < in.size(); c++) for (size_t i = 0; i < size_t(window); i++) optimal[c][i] = optimal[c][i] * transition[i] + wanted[c][i] * transition[size_t(window) + i];
  }
  target = from + hop;
  for (size_t c = 0; c < in.size(); c++) {
    float* o = out[c].data() + complete; const float* p = optimal[c].data();
    if (started) for (int i = 0; i < hop; i++) o[i] = o[i] * overlap[size_t(hop + i)] + p[i] * overlap[size_t(i)];
    else memcpy(o, p, size_t(hop) * 4);
    memcpy(o + hop, p + hop, size_t(hop) * 4);
  }
  complete += hop; started = true;
  return true;
}

int Tempo::take(float* to, int n, double speed) {
  int done = 0;
  do {
    const int k = std::min(complete, n - done);
    if (k <= 0) continue;
    for (size_t c = 0; c < out.size(); c++) { float* o = out[c].data(); for (int i = 0; i < k; i++) to[size_t(done + i) * out.size() + c] = o[i]; memmove(o, o + k, (out[c].size() - size_t(k)) * 4); }
    complete -= k; done += k;
  } while (done < n && speed != 1 && iterate(speed));
  if (speed != 1 || done) return done;   // (one time for all that is taken)
  // What comes next in the sound itself: it is what the half window still open was taken from.
  if (started) { started = false; outputTime = target; drop(target); }
  const int k = std::min(n, frames - target);
  if (k <= 0) return 0;
  for (size_t c = 0; c < in.size(); c++) for (int i = 0; i < k; i++) to[size_t(i) * in.size() + c] = in[c][size_t(target + i)];
  target += k; outputTime = target; drop(target);
  return k;
}
