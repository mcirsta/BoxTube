#include "vp9feed.h"
#include <algorithm>

namespace {
struct Reader {
  const std::vector<uint8_t>& d; size_t n = 0; bool over = false;
  unsigned get(int k) {
    unsigned v = 0;
    while (k--) { if (n >= d.size() * 8) { over = true; return 0; } v = v << 1 | (d[n >> 3] >> (7 - (n & 7)) & 1); n++; }
    return v;
  }
};
struct Writer {
  std::vector<uint8_t> d; size_t n = 0;
  void put(unsigned v, int k) { while (k--) { if (!(n & 7)) d.push_back(0); d[n >> 3] |= (v >> k & 1) << (7 - (n & 7)); n++; } }
};
// The arithmetic coder of VP9's compressed parts (specification 9.2, the other way round).
struct BoolCoder {
  std::vector<uint8_t> d; unsigned low = 0, range = 255; int count = -24;
  void put(int bit, int prob) {
    const unsigned split = 1 + (((range - 1) * prob) >> 8);
    if (bit) { low += split; range -= split; } else range = split;
    int shift = 0; while ((range << shift) < 128) shift++;
    range <<= shift; count += shift;
    if (count >= 0) {
      const int offset = shift - count;
      if ((low << (offset - 1)) & 0x80000000u) { int x = int(d.size()) - 1; while (x >= 0 && d[x] == 0xff) d[x--] = 0; if (x >= 0) d[x]++; }
      d.push_back(uint8_t(low >> (24 - offset)));
      low <<= offset; shift = count; low &= 0xffffff; count -= 8;
    }
    low <<= shift;
  }
};
int superblocks(int px) { return (px + 63) >> 6; }
int minLog2Tiles(int w) { int k = 0; while ((64 << k) < superblocks(w)) k++; return k; }
int maxLog2Tiles(int w) { int k = 1; while ((superblocks(w) >> k) >= 4) k++; return k - 1; }
}

bool Vp9Feed::parse(Vp9Frame& f) {
  Reader r{f.data};
  if (r.get(2) != 2) return false;
  f.profile = r.get(1); f.profile |= r.get(1) << 1;
  if (f.profile == 3) r.get(1);
  if (r.get(1)) { f.showExisting = f.visible = true; f.slot = r.get(3); return !r.over; }
  f.key = !r.get(1); f.visible = r.get(1);
  const bool errorRes = r.get(1);
  auto colour = [&] {
    if (f.profile >= 2) r.get(1);
    if (r.get(3) != 7) { r.get(1); if (f.profile & 1) r.get(3); } else if (f.profile & 1) r.get(1);
  };
  auto size = [&] { f.width = r.get(16) + 1; f.height = r.get(16) + 1; };
  auto render = [&] { if (r.get(1)) r.get(32); };
  if (f.key) {
    if (r.get(24) != 0x498342) return false;
    colour(); size(); render(); f.refresh = 0xff;
  } else {
    f.intraOnly = f.visible ? false : r.get(1);
    if (!errorRes) r.get(2);
    if (f.intraOnly) {
      if (r.get(24) != 0x498342) return false;
      if (f.profile > 0) colour();
      f.refresh = r.get(8); size(); render();
    } else {
      f.refresh = r.get(8);
      int ref[3]; for (int& x : ref) { x = r.get(3); r.get(1); }
      bool found = false;
      for (int i = 0; i < 3 && !found; i++) if (r.get(1)) { found = true; f.width = m_w[ref[i]]; f.height = m_h[ref[i]]; }
      if (!found) size();
      render();
      r.get(1); if (!r.get(1)) r.get(2);   // high precision vectors; interpolation filter
    }
  }
  if (!errorRes) r.get(2);
  r.get(2);
  r.get(9);                                 // loop filter
  if (r.get(1) && r.get(1)) for (int i = 0; i < 6; i++) if (r.get(1)) r.get(7);
  r.get(8); for (int i = 0; i < 3; i++) if (r.get(1)) r.get(5);   // quantizer
  if (r.get(1)) {                           // segmentation
    if (r.get(1)) {
      for (int i = 0; i < 7; i++) if (r.get(1)) r.get(8);
      if (r.get(1)) for (int i = 0; i < 3; i++) if (r.get(1)) r.get(8);
    }
    if (r.get(1)) {
      r.get(1);
      static const int bits[4] = {8, 6, 2, 0}, sign[4] = {1, 1, 0, 0};
      for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) if (r.get(1)) r.get(bits[j] + sign[j]);
    }
  }
  if (f.width <= 0 || f.height <= 0) return false;
  for (int k = minLog2Tiles(f.width), m = maxLog2Tiles(f.width); k < m && r.get(1); k++) {}
  if (r.get(1)) r.get(1);
  const unsigned compressed = r.get(16);
  f.headerBits = r.n; f.headerBytes = (r.n + 7) / 8;
  if (r.over || !compressed || f.headerBytes + compressed > f.data.size()) return false;
  for (int i = 0; i < 8; i++) if (f.refresh >> i & 1) { m_w[i] = f.width; m_h[i] = f.height; }
  return true;
}

bool Vp9Feed::split(const uint8_t* d, size_t n, std::vector<Vp9Frame>& out) {
  out.clear();
  if (!n) return false;
  const uint8_t m = d[n - 1];
  if ((m & 0xe0) == 0xc0) {   // superframe index, annex B
    const int frames = (m & 7) + 1, mag = (m >> 3 & 3) + 1; const size_t index = 2 + size_t(frames) * mag;
    if (n >= index && d[n - index] == m) {
      const uint8_t* x = d + n - index + 1; size_t at = 0;
      for (int i = 0; i < frames; i++) {
        size_t z = 0; for (int j = 0; j < mag; j++) z |= size_t(*x++) << (8 * j);
        if (z > n - index - at) return false;
        if (z) { out.emplace_back(); out.back().data.assign(d + at, d + at + z); if (!parse(out.back())) return false; }
        at += z;
      }
      return !out.empty();
    }
  }
  out.emplace_back(); out.back().data.assign(d, d + n);
  return parse(out.back());
}

// The same frame with show_frame set. An inter frame then has no intra_only bit: the rest of its header moves up by one.
std::vector<uint8_t> Vp9Feed::makeVisible(const Vp9Frame& f) {
  Reader r{f.data}; Writer w;
  const int before = 4 + (f.profile == 3) + 2;   // marker, profile, show_existing_frame, frame_type
  w.put(r.get(before), before);
  r.get(1); w.put(1, 1);
  w.put(r.get(1), 1);                            // error_resilient_mode
  if (!f.key) r.get(1);
  while (r.n < f.headerBits) w.put(r.get(1), 1);
  w.d.insert(w.d.end(), f.data.begin() + f.headerBytes, f.data.end());
  return w.d;
}

// A hidden frame of the same size that is stored nowhere and leaves every state kept between frames as it was. Zeros in
// its compressed parts read as "no change" and as flat blocks whatever the probabilities in force are.
std::vector<uint8_t> Vp9Feed::emptyHidden(const Vp9Frame& a) {
  int ref = 0; while (!(a.refresh >> ref & 1)) ref++;
  BoolCoder c;                                   // marker; transforms up to 32x32; nothing else changes
  for (int bit : {0, 1, 1, 0}) c.put(bit, 128);
  for (int i = 0; i < 64; i++) c.put(0, 128);    // and no padding after it: VideoToolbox then refuses the frame
  Writer w;
  w.put(2, 2); w.put(a.profile & 1, 1); w.put(a.profile >> 1, 1); if (a.profile == 3) w.put(0, 1);
  w.put(0, 1); w.put(1, 1); w.put(0, 1); w.put(0, 1);   // inter frame, hidden, not error resilient
  w.put(0, 1); w.put(0, 2); w.put(0, 8);                // not intra only, contexts kept, stored nowhere
  for (int i = 0; i < 3; i++) { w.put(ref, 3); w.put(0, 1); }
  w.put(1, 1); w.put(0, 1);                             // the reference's size
  w.put(0, 1); w.put(0, 1); w.put(0, 2);
  w.put(0, 1); w.put(1, 1); w.put(0, 2);                // contexts not saved, not adapted
  w.put(0, 9); w.put(0, 1);                             // no loop filter, its deltas not touched
  w.put(60, 8); w.put(0, 3);
  w.put(0, 1);                                          // no segmentation, its map not touched
  const int k = minLog2Tiles(a.width);
  if (k < maxLog2Tiles(a.width)) w.put(0, 1);
  w.put(0, 1);
  w.put(unsigned(c.d.size()), 16);
  std::vector<uint8_t> out = w.d;
  out.insert(out.end(), c.d.begin(), c.d.end());
  const int tiles = 1 << k;
  const size_t each = 256 + size_t(superblocks(a.width) / tiles + 1) * superblocks(a.height) * 4;
  for (int i = 0; i < tiles; i++) {
    if (i < tiles - 1) for (int s = 24; s >= 0; s -= 8) out.push_back(uint8_t(each >> s));
    out.resize(out.size() + each);
  }
  out.back() = 0;
  return out;
}

std::vector<uint8_t> Vp9Feed::pack() {
  std::vector<uint8_t> out;
  if (m_pending.size() == 1) out.swap(m_pending[0]);
  else {
    const uint8_t marker = uint8_t(0xc0 | 3 << 3 | (m_pending.size() - 1));
    for (auto& f : m_pending) out.insert(out.end(), f.begin(), f.end());
    out.push_back(marker);
    for (auto& f : m_pending) for (int s = 0; s < 32; s += 8) out.push_back(uint8_t(f.size() >> s));
    out.push_back(marker);
  }
  m_pending.clear();
  return out;
}

void Vp9Feed::reset() { m_pending.clear(); m_pendingSlots = 0; }

std::vector<Vp9Step> Vp9Feed::steps(const std::vector<Vp9Frame>& packet, const std::deque<std::vector<Vp9Frame>>& ahead) {
  std::vector<Vp9Step> out;
  // Could frame i of the packet be shown later? Yes too if it is still kept at the end of what is known.
  auto shownLater = [&](size_t i) {
    int alive = packet[i].refresh;
    auto one = [&](const Vp9Frame& f) { if (f.showExisting) return (alive >> f.slot & 1) != 0; alive &= ~f.refresh; return false; };
    for (size_t j = i + 1; j < packet.size(); j++) if (one(packet[j])) return true;
    for (auto& p : ahead) for (auto& f : p) { if (one(f)) return true; if (!alive) return false; }
    return alive != 0;
  };
  for (size_t i = 0; i < packet.size(); i++) {
    const Vp9Frame& f = packet[i];
    if (f.showExisting) { Vp9Step s; s.slot = f.slot; out.push_back(s); continue; }
    if (f.key) reset();
    const bool convert = !f.visible && !f.intraOnly && f.refresh && (convertAll || shownLater(i));
    if (!f.visible && !convert) {
      if (m_pending.size() == 7) m_pending.erase(m_pending.begin());   // cannot be packed: broken anyway
      m_pending.push_back(f.data); m_pendingSlots |= f.refresh;
      continue;
    }
    m_pending.push_back(convert ? makeVisible(f) : f.data);
    Vp9Step s;
    s.sample = pack(); s.store = f.refresh; s.forget = m_pendingSlots & ~f.refresh; s.show = f.visible;
    m_pendingSlots = 0;
    out.push_back(std::move(s));
    if (convert) { converted++; m_pending.push_back(emptyHidden(f)); }
  }
  return out;
}
