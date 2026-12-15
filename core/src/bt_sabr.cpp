// SABR session (bt_sabr.h). Message layouts: LuanRT/googlevideo's protos, as copied in SmartTube's SABR library
// (build/research/smarttube/.../library/sabr/src/main/proto); checked against the server in report/plan-sabr.md.
#include "bt_sabr.h"
#include "bt_http.h"
#include <cstdlib>
#include <cstring>

namespace sabr {

// ---------------------------------------------------------------- protobuf
void PbWriter::varint(uint64_t v) {
  do { unsigned char b = v & 0x7f; v >>= 7; if (v) b |= 0x80; out.push_back((char)b); } while (v);
}
void PbWriter::bytes(int field, const void* p, size_t n) { tag(field, 2); varint(n); out.append((const char*)p, n); }

bool PbReader::next(int& field, int& wire, uint64_t& value, const unsigned char*& data, size_t& len) {
  auto rv = [&](uint64_t& v) { v = 0; for (int s = 0; s < 64 && p < end; s += 7) { unsigned char b = *p++; v |= (uint64_t)(b & 0x7f) << s; if (!(b & 0x80)) return true; } return false; };
  if (p >= end) return false;
  uint64_t key; if (!rv(key)) return false;
  field = (int)(key >> 3); wire = (int)(key & 7); value = 0; data = nullptr; len = 0;
  if (wire == 0) return rv(value);
  if (wire == 2) { uint64_t n; if (!rv(n) || n > (uint64_t)(end - p)) return false; data = p; len = (size_t)n; p += n; return true; }
  if (wire == 5) { if (end - p < 4) return false; p += 4; return true; }
  if (wire == 1) { if (end - p < 8) return false; p += 8; return true; }
  return false;
}

std::string base64Decode(const std::string& s) {
  std::string out; unsigned v = 0; int bits = 0;
  for (char ch : s) {
    int d = ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ? ch - '0' + 52
          : ch == '+' || ch == '-' ? 62 : ch == '/' || ch == '_' ? 63 : ch == '=' || ch == '%' ? -2 : -1;
    if (d == -2) break;          // padding (or "%3D", escaped padding)
    if (d < 0) return {};
    v = v << 6 | (unsigned)d; bits += 6;
    if (bits >= 8) { bits -= 8; out.push_back((char)(v >> bits & 0xff)); }
  }
  return out;
}

static void formatId(PbWriter& w, int field, const Format& f) {
  PbWriter m; m.i64(1, f.itag);
  if (!f.lmt.empty()) m.i64(2, (int64_t)strtoull(f.lmt.c_str(), nullptr, 10));
  if (!f.xtags.empty()) m.str(3, f.xtags);
  w.msg(field, m);
}

static std::string withParam(const std::string& url, const std::string& key, const std::string& value) {
  const std::string k = key + "=";
  size_t q = url.find('?'), at = std::string::npos;
  for (size_t i = q; i != std::string::npos && i < url.size(); i = url.find('&', i + 1))
    if (url.compare(i + 1, k.size(), k) == 0) { at = i + 1; break; }
  if (at == std::string::npos) return url + (q == std::string::npos ? "?" : "&") + k + value;
  size_t e = url.find('&', at);
  return url.substr(0, at) + k + value + (e == std::string::npos ? "" : url.substr(e));
}

// ---------------------------------------------------------------- session
Session::Session(std::string url, std::string config, Client client, std::string poToken, std::vector<Format> tracks, std::string caFile)
  : url_(std::move(url)), config_(std::move(config)), pot_(std::move(poToken)), caFile_(std::move(caFile)), client_(std::move(client)),
    tracks_(std::move(tracks)), ranges_(tracks_.size()) {}

int Session::trackOf(int itag) const { for (size_t i = 0; i < tracks_.size(); i++) if (tracks_[i].itag == itag) return (int)i; return -1; }

void Session::seek(bool init) { for (Range& r : ranges_) { r.any = false; if (init) r.initialized = false; } }

bool Session::rangeEnd(int track, long long& endMs) const {
  if (track < 0 || track >= (int)ranges_.size() || !ranges_[track].any) return false;
  endMs = ranges_[track].startMs + ranges_[track].durationMs;
  return true;
}

long long Session::bufferedEndMs() const {
  long long e = -1;
  for (const Range& r : ranges_) { if (!r.any) return -1; const long long x = r.startMs + r.durationMs; if (e < 0 || x < e) e = x; }
  return e;
}

bool Session::finished() const {
  for (const Range& r : ranges_) if (!r.any || r.lastSeq < 0 || r.endSeq < r.lastSeq) return false;
  return !ranges_.empty();
}

std::string Session::body(long long t) const {
  const Format* video = tracks_.size() > 1 ? &tracks_[1] : nullptr;
  const int height = video && video->height ? video->height : 360;
  PbWriter abr;
  abr.i64(16, height);                 // last_manual_selected_resolution
  abr.i64(21, height);                 // sticky_resolution: keep to this quality
  abr.i64(23, 50000000);               // bandwidth_estimate (bits/s): high, so the server does not step down by itself
  abr.i64(28, t);                      // player_time_ms
  abr.i64(34, 1);                      // visibility
  abr.i64(40, video ? 0 : 1);          // enabled_track_types_bitfield: 0 audio and video, 1 audio only
  PbWriter w;
  w.msg(1, abr);
  for (size_t i = 0; i < tracks_.size(); i++) if (ranges_[i].initialized) formatId(w, 2, tracks_[i]);   // selected_format_ids
  for (size_t i = 0; i < tracks_.size(); i++) {                                                          // buffered_ranges
    const Range& r = ranges_[i];
    if (!r.any) continue;
    PbWriter br, tr;
    formatId(br, 1, tracks_[i]);
    br.i64(2, r.startMs); br.i64(3, r.durationMs); br.i64(4, r.startSeq); br.i64(5, r.endSeq);
    tr.i64(1, r.startMs); tr.i64(2, r.durationMs); tr.i64(3, 1000);
    br.msg(6, tr);
    w.msg(3, br);
  }
  w.i64(4, t);
  w.bytes(5, config_.data(), config_.size());
  formatId(w, 16, tracks_[0]);                          // preferred audio
  if (video) formatId(w, 17, *video);                   // preferred video
  PbWriter ci, sc;
  if (!client_.deviceMake.empty()) ci.str(12, client_.deviceMake);
  if (!client_.deviceModel.empty()) ci.str(13, client_.deviceModel);
  ci.i64(16, client_.id); ci.str(17, client_.version);
  if (!client_.osName.empty()) ci.str(18, client_.osName);
  if (!client_.osVersion.empty()) ci.str(19, client_.osVersion);
  sc.msg(1, ci);
  if (!pot_.empty()) sc.bytes(2, pot_.data(), pot_.size());
  if (!cookie_.empty()) sc.bytes(3, cookie_.data(), cookie_.size());
  for (const Context& c : contexts_) if (c.send && !c.value.empty()) { PbWriter x; x.i64(1, c.type); x.bytes(2, c.value.data(), c.value.size()); sc.msg(5, x); }
  for (const Context& c : contexts_) if (c.send && c.value.empty()) sc.i64(6, c.type);
  w.msg(19, sc);
  return w.out;
}

namespace {
// UMP framing: a part is a type and a size, each a variable-length number (the first byte says how many bytes), then
// the part's bytes. Parsed incrementally on the network buffers.
int umpLen(unsigned char b0) { return b0 < 128 ? 1 : b0 < 192 ? 2 : b0 < 224 ? 3 : b0 < 240 ? 4 : 5; }
uint64_t umpValue(const unsigned char* b, int n) {
  if (n == 1) return b[0];
  if (n == 2) return (b[0] & 0x3f) + 64ull * b[1];
  if (n == 3) return (b[0] & 0x1f) + 32ull * (b[1] + 256ull * b[2]);
  if (n == 4) return (b[0] & 0x0f) + 16ull * (b[1] + 256ull * (b[2] + 256ull * b[3]));
  return b[1] | (uint64_t)b[2] << 8 | (uint64_t)b[3] << 16 | (uint64_t)b[4] << 24;
}
enum Part { MEDIA_HEADER = 20, MEDIA = 21, MEDIA_END = 22, NEXT_REQUEST_POLICY = 35, FORMAT_INIT = 42, SABR_REDIRECT = 43,
            SABR_ERROR = 44, RELOAD_PLAYER_RESPONSE = 46, CONTEXT_UPDATE = 57, PROTECTION_STATUS = 58, CONTEXT_SENDING_POLICY = 59 };
const size_t kMaxControlPart = 1 << 20;   // a control part bigger than this is not one

struct Open { int id = 0; Segment seg; long long got = 0; bool take = false; bool foreign = false; };
}  // namespace

Answer Session::request(long long t, Sink& sink) {
  Answer a;
  HttpRequest rq; rq.method = "POST"; rq.timeoutSec = 120;
  rq.url = withParam(url_, "rn", std::to_string(++rn_));
  rq.body = body(t);
  rq.headers = {"content-type: application/x-protobuf", "accept: application/vnd.yt-ump", "accept-encoding: identity",
                "user-agent: " + client_.userAgent, "origin: https://www.youtube.com", "referer: https://www.youtube.com/"};

  // Parser state: the part header being read, then the part's bytes (copied for control parts, passed on for media).
  unsigned char hdr[10]; int hdrHave = 0, typeLen = 0, sizeLen = 0;
  uint64_t type = 0, left = 0; bool inPart = false;
  std::string ctl;                               // a control part's bytes
  unsigned char mid[5]; int midHave = 0, midLen = 0; Open* media = nullptr;   // MEDIA: its header id first
  std::vector<Open> open;
  std::string redirect;
  bool failed = false;
  auto fail = [&](const std::string& e) { if (a.error.empty()) a.error = e; failed = true; };

  auto onControl = [&](int partType, const unsigned char* p, size_t n) {
    PbReader r(p, n); int f, w; uint64_t v; const unsigned char* d; size_t len;
    switch (partType) {
      case MEDIA_HEADER: {
        Open o; int itag = 0; std::string lmt;
        while (r.next(f, w, v, d, len)) {
          if (f == 1) o.id = (int)v; else if (f == 3) itag = (int)v; else if (f == 4) lmt = std::to_string(v);
          else if (f == 6) o.seg.offset = (long long)v; else if (f == 8) o.seg.init = v != 0; else if (f == 9) o.seg.seq = (int)v;
          else if (f == 11) o.seg.startMs = (long long)v; else if (f == 12) o.seg.durationMs = (long long)v; else if (f == 14) o.seg.length = (long long)v;
        }
        const int tr = trackOf(itag);
        if (tr < 0) { o.foreign = true; open.push_back(o); return; }
        const Format& fm = tracks_[tr];
        o.seg.track = tr;
        // The checks of plan-sabr.md: the format it fills, and inside the file.
        if (!lmt.empty() && !fm.lmt.empty() && lmt != fm.lmt) { fail("SABR sent itag " + std::to_string(itag) + " last-modified " + lmt + ", not " + fm.lmt); return; }
        if (o.seg.offset < 0 || (fm.size > 0 && o.seg.offset + o.seg.length > fm.size)) { fail("SABR segment outside the file (itag " + std::to_string(itag) + ")"); return; }
        o.take = sink.begin(o.seg);
        open.push_back(o);
        return;
      }
      case MEDIA_END: {
        if (!n) return;
        const int id = (int)umpValue(p, umpLen(p[0]) <= (int)n ? umpLen(p[0]) : 1);
        for (size_t i = 0; i < open.size(); i++) if (open[i].id == id) {
          Open o = open[i]; open.erase(open.begin() + (long)i);
          if (o.foreign) return;
          const bool complete = !o.seg.length || o.got == o.seg.length;
          if (o.take) sink.end(o.seg, complete);
          if (!complete) { fail("SABR segment incomplete (itag " + std::to_string(tracks_[o.seg.track].itag) + ")"); return; }
          if (o.seg.init) return;
          a.segments++;
          Range& rg = ranges_[o.seg.track];   // what is buffered: one run per track, from the last seek
          if (rg.any && o.seg.seq == rg.endSeq + 1) { rg.endSeq = o.seg.seq; rg.durationMs = o.seg.startMs + o.seg.durationMs - rg.startMs; }
          else if (!rg.any || o.seg.seq < rg.startSeq || o.seg.seq > rg.endSeq) { rg.any = true; rg.startSeq = rg.endSeq = o.seg.seq; rg.startMs = o.seg.startMs; rg.durationMs = o.seg.durationMs; }
          return;
        }
        return;
      }
      case NEXT_REQUEST_POLICY:
        while (r.next(f, w, v, d, len)) { if (f == 4) a.backoffMs = (long long)v; else if (f == 7 && w == 2) cookie_.assign((const char*)d, len); }
        return;
      case FORMAT_INIT: {
        int itag = -1; long long last = -1;
        while (r.next(f, w, v, d, len)) {
          if (f == 2 && w == 2) { PbReader q(d, len); int f2, w2; uint64_t v2; const unsigned char* d2; size_t l2; while (q.next(f2, w2, v2, d2, l2)) if (f2 == 1) itag = (int)v2; }
          else if (f == 4) last = (long long)v;
        }
        const int tr = trackOf(itag);
        if (tr >= 0) { ranges_[tr].initialized = true; if (last >= 0) ranges_[tr].lastSeq = (int)last; }
        return;
      }
      case SABR_REDIRECT: while (r.next(f, w, v, d, len)) if (f == 1 && w == 2) redirect.assign((const char*)d, len); return;
      case SABR_ERROR: {
        std::string e = "SABR_ERROR"; while (r.next(f, w, v, d, len)) { if (f == 1 && w == 2) e += " " + std::string((const char*)d, len); else if (f == 2) e += " action " + std::to_string(v); }
        fail(e); return;
      }
      case RELOAD_PLAYER_RESPONSE: a.reload = true; fail("SABR asks for a new player response"); return;
      case PROTECTION_STATUS: while (r.next(f, w, v, d, len)) if (f == 1) a.protection = (int)v; return;
      case CONTEXT_UPDATE: {   // values the server wants echoed back in later requests
        Context c; bool keep = false, byDefault = false;
        while (r.next(f, w, v, d, len)) { if (f == 1) c.type = (int)v; else if (f == 3 && w == 2) c.value.assign((const char*)d, len); else if (f == 4) byDefault = v != 0; else if (f == 5) keep = v == 2; }
        for (Context& x : contexts_) if (x.type == c.type) { if (!keep) { x.value = c.value; if (byDefault) x.send = true; } return; }
        c.send = byDefault; contexts_.push_back(c);
        return;
      }
      case CONTEXT_SENDING_POLICY: {   // 1 start sending, 2 stop sending, 3 discard; repeated, packed or not
        auto each = [&](int field, uint64_t type) {
          for (size_t i = 0; i < contexts_.size(); i++) if (contexts_[i].type == (int)type) {
            if (field == 1) contexts_[i].send = true; else if (field == 2) contexts_[i].send = false; else contexts_.erase(contexts_.begin() + (long)i);
            return;
          }
          if (field == 1) { Context c; c.type = (int)type; c.send = true; contexts_.push_back(c); }   // asked for before a value came: listed as unsent
        };
        while (r.next(f, w, v, d, len)) {
          if (f < 1 || f > 3) continue;
          if (w == 0) each(f, v);
          else if (w == 2) {   // packed: varints one after another
            for (const unsigned char *q = d, *qe = d + len; q < qe;) {
              uint64_t n2 = 0; int sh = 0;
              while (q < qe) { const unsigned char b = *q++; n2 |= (uint64_t)(b & 0x7f) << sh; sh += 7; if (!(b & 0x80)) break; }
              each(f, n2);
            }
          }
        }
        return;
      }
      default: return;   // request identifiers, start policy, cancellation policy, ...: nothing to do
    }
  };

  // Hands bytes of the current part on: media straight to the sink, control parts collected.
  auto partBytes = [&](const unsigned char* p, size_t n) {
    if (type == MEDIA) {
      while (n && midHave < (midLen ? midLen : 1)) {   // the header id, then the media bytes
        mid[midHave++] = *p++; n--;
        if (midHave == 1) midLen = umpLen(mid[0]);
        if (midHave == midLen) {
          const int id = (int)umpValue(mid, midLen);
          media = nullptr;
          for (Open& o : open) if (o.id == id) media = &o;
        }
      }
      if (!n) return;
      if (!media) return;   // bytes of a header we never saw: dropped
      if (media->foreign) { a.foreignBytes += (long long)n; return; }
      if (media->seg.length && media->got + (long long)n > media->seg.length) { fail("SABR segment longer than announced"); return; }
      const long long at = media->seg.offset + media->got;
      media->got += (long long)n; a.mediaBytes += (long long)n;
      if (media->take && !sink.data(media->seg, at, p, n)) { a.stopped = true; failed = true; }
      return;
    }
    ctl.append((const char*)p, n);
  };

  rq.sink = [&](const unsigned char* p, size_t n) {
    while (n && !failed) {
      if (!inPart) {   // the part's type and size
        hdr[hdrHave++] = *p++; n--;
        if (hdrHave == 1) typeLen = umpLen(hdr[0]);
        if (hdrHave == typeLen + 1) sizeLen = umpLen(hdr[typeLen]);
        if (hdrHave > typeLen && hdrHave == typeLen + sizeLen) {
          type = umpValue(hdr, typeLen); left = umpValue(hdr + typeLen, sizeLen);
          hdrHave = 0; inPart = true; ctl.clear(); midHave = 0; midLen = 0; media = nullptr;
          if (type != MEDIA && left > kMaxControlPart) { fail("SABR answer is not UMP"); break; }
          if (!left) { inPart = false; onControl((int)type, nullptr, 0); }
        }
        continue;
      }
      const size_t take = (size_t)(left < n ? left : n);
      partBytes(p, take); p += take; n -= take; left -= take;
      if (!left) { inPart = false; if (type != MEDIA) onControl((int)type, (const unsigned char*)ctl.data(), ctl.size()); }
    }
    return !failed;
  };

  rq.stop = [&] { if (sink.stop()) { a.stopped = true; failed = true; } return a.stopped; };
  static thread_local Http http;
  if (http.getCaFile() != caFile_) http.setCaFile(caFile_);
  HttpResponse rs;
  const bool ok = http.perform(rq, rs);
  a.http = rs.status;
  if (a.stopped) { a.error.clear(); return a; }   // the sink had enough: not an error
  if (!ok && a.error.empty()) a.error = "SABR request: " + rs.err;
  else if (rs.status != 200) a.error = "SABR request: HTTP " + std::to_string(rs.status);
  else if (a.error.empty() && (inPart || hdrHave)) a.error = "SABR answer cut short";
  for (Open& o : open) if (o.take) sink.end(o.seg, false);   // segments the answer did not finish
  if (!redirect.empty()) { url_ = redirect; a.redirected = true; }
  return a;
}

// ---------------------------------------------------------------- index
static uint64_t be(const unsigned char* p, int n) { uint64_t v = 0; for (int i = 0; i < n; i++) v = v << 8 | p[i]; return v; }

// MP4: the sidx box among the top-level boxes. Segments follow the box, one per reference.
static bool sidx(const unsigned char* p, size_t n, std::vector<Cue>& out) {
  for (size_t at = 0; at + 8 <= n;) {
    uint64_t size = be(p + at, 4); size_t hdr = 8;
    if (size == 1) { if (at + 16 > n) return false; size = be(p + at + 8, 8); hdr = 16; }
    if (size < hdr) return false;
    if (memcmp(p + at + 4, "sidx", 4) != 0) { at += (size_t)size; continue; }
    if (at + size > n) return false;
    const unsigned char* b = p + at + hdr; const unsigned char* e = p + at + size;
    if (e - b < 12) return false;
    const int version = b[0];
    const uint64_t timescale = be(b + 8, 4);
    b += 12;
    if (e - b < (version ? 20 : 12)) return false;
    uint64_t t = version ? be(b, 8) : be(b, 4);
    uint64_t off = at + size + (version ? be(b + 8, 8) : be(b + 4, 4));
    b += version ? 16 : 8;
    const int count = (int)be(b + 2, 2); b += 4;
    if (!timescale || e - b < 12LL * count) return false;
    out.clear();
    for (int i = 0; i < count; i++, b += 12) {
      out.push_back({(long long)off, (long long)(t * 1000 / timescale)});
      off += be(b, 4) & 0x7fffffff; t += be(b + 4, 4);
    }
    return !out.empty();
  }
  return false;
}

// WebM: EBML. Cues (CuePoint: CueTime, CueTrackPositions: CueClusterPosition) inside the Segment; positions count
// from the Segment's data, times in the Segment's timecode scale (Info), 1 ms unless it says otherwise.
static bool ebml(const unsigned char*& p, const unsigned char* e, uint32_t& id, uint64_t& size) {
  if (p >= e) return false;
  int n = 1; while (n <= 4 && !(p[0] & (0x80 >> (n - 1)))) n++;
  if (n > 4 || e - p < n) return false;
  id = (uint32_t)be(p, n); p += n;
  if (p >= e) return false;
  int m = 1; while (m <= 8 && !(p[0] & (0x80 >> (m - 1)))) m++;
  if (m > 8 || e - p < m) return false;
  size = p[0] & (0xff >> m); bool all = size == (uint64_t)(0xff >> m);
  for (int i = 1; i < m; i++) { size = size << 8 | p[i]; if (p[i] != 0xff) all = false; }
  p += m;
  if (all) size = ~0ull;   // unknown size
  return true;
}
static bool cues(const unsigned char* p, size_t n, std::vector<Cue>& out) {
  const unsigned char* b = p; const unsigned char* e = p + n;
  uint32_t id; uint64_t size;
  while (ebml(b, e, id, size)) {   // the EBML header, then the Segment
    if (id == 0x18538067) break;
    if (size > (uint64_t)(e - b)) return false;
    b += size;
  }
  if (id != 0x18538067) return false;
  const unsigned char* seg = b;
  uint64_t scale = 1000000;
  while (ebml(b, e, id, size)) {
    if (id == 0x1F43B675) return false;   // a Cluster: the Cues come after the media, not in the init segment
    if (size > (uint64_t)(e - b)) return false;
    const unsigned char* ce = b + size;
    if (id == 0x1549A966) {   // Info: TimecodeScale
      uint32_t i1; uint64_t s1;
      for (const unsigned char* q = b; ebml(q, ce, i1, s1) && s1 <= (uint64_t)(ce - q); q += s1)
        if (i1 == 0x2AD7B1) scale = be(q, (int)s1);
    } else if (id == 0x1C53BB6B) {   // Cues
      out.clear();
      uint32_t i1, i2, i3; uint64_t s1, s2, s3;
      for (const unsigned char* q = b; ebml(q, ce, i1, s1) && s1 <= (uint64_t)(ce - q); q += s1) {
        if (i1 != 0xBB) continue;   // CuePoint
        long long t = -1, pos = -1;
        for (const unsigned char* r = q; ebml(r, q + s1, i2, s2) && s2 <= (uint64_t)(q + s1 - r); r += s2) {
          if (i2 == 0xB3) t = (long long)be(r, (int)s2);
          else if (i2 == 0xB7)
            for (const unsigned char* x = r; ebml(x, r + s2, i3, s3) && s3 <= (uint64_t)(r + s2 - x); x += s3)
              if (i3 == 0xF1 && pos < 0) pos = (long long)be(x, (int)s3);
        }
        if (t >= 0 && pos >= 0) out.push_back({(long long)(seg - p) + pos, (long long)((uint64_t)t * scale / 1000000)});
      }
      return !out.empty();
    }
    b = ce;
  }
  return false;
}

bool readIndex(const unsigned char* p, size_t n, std::vector<Cue>& out) {
  return n >= 8 && (memcmp(p + 4, "ftyp", 4) == 0 ? sidx(p, n, out) : cues(p, n, out));
}

}  // namespace sabr
