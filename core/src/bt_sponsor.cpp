// SponsorBlock: the stretches of a video that its users have marked (sponsors, intros, reminders to subscribe...),
// from the public database at sponsor.ajay.app (CC BY-NC-SA 4.0). The lookup sends only the first 5 hex characters
// of the SHA-256 of the video id: the server answers for every video whose hash starts so, and the right one is kept
// here, so it never learns which video is watched. No cookies, no account.
#include "bt_sponsor.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" {
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

namespace {

// A small JSON reader: enough for the answer's arrays, objects, strings and numbers.
struct J {
  enum T { Null, Num, Str, Arr, Obj } t = Null;
  double num = 0;
  std::string str;
  std::vector<J> arr;
  std::vector<std::pair<std::string, J>> obj;
  const J* get(const char* k) const { for (auto& p : obj) if (p.first == k) return &p.second; return nullptr; }
};

struct Reader {
  const char* p; const char* e; int depth = 0;
  void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
  bool str(std::string& s) {
    if (p >= e || *p != '"') return false;
    for (++p; p < e && *p != '"'; ++p) {
      if (*p != '\\') { s += *p; continue; }
      if (++p >= e) return false;
      switch (*p) {
        case 'n': s += '\n'; break; case 't': s += '\t'; break; case 'r': s += '\r'; break;
        case 'b': s += '\b'; break; case 'f': s += '\f'; break;
        case 'u': {   // as UTF-8 (only descriptions have these, and they are not used)
          if (e - p < 5) return false;
          const unsigned c = (unsigned)strtoul(std::string(p + 1, 4).c_str(), nullptr, 16); p += 4;
          if (c < 0x80) s += char(c);
          else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
          else { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
          break;
        }
        default: s += *p;
      }
    }
    if (p >= e) return false;
    ++p; return true;
  }
  bool val(J& v) {
    ws();
    if (p >= e || ++depth > 32) return false;
    bool ok = true;
    if (*p == '{') {
      v.t = J::Obj; ++p; ws();
      if (p < e && *p == '}') ++p;
      else for (;;) {
        std::string k; ws();
        if (!str(k)) { ok = false; break; }
        ws(); if (p >= e || *p++ != ':') { ok = false; break; }
        v.obj.emplace_back(std::move(k), J());
        if (!val(v.obj.back().second)) { ok = false; break; }
        ws(); if (p < e && *p == ',') { ++p; continue; }
        if (p < e && *p == '}') { ++p; break; }
        ok = false; break;
      }
    } else if (*p == '[') {
      v.t = J::Arr; ++p; ws();
      if (p < e && *p == ']') ++p;
      else for (;;) {
        v.arr.emplace_back();
        if (!val(v.arr.back())) { ok = false; break; }
        ws(); if (p < e && *p == ',') { ++p; continue; }
        if (p < e && *p == ']') { ++p; break; }
        ok = false; break;
      }
    } else if (*p == '"') { v.t = J::Str; ok = str(v.str); }
    else if (*p == '-' || (*p >= '0' && *p <= '9')) {
      v.t = J::Num; char* end = nullptr;
      v.num = strtod(std::string(p, std::min<size_t>(e - p, 40)).c_str(), &end);
      const char* q = p; while (q < e && strchr("+-.eE0123456789", *q)) ++q; p = q;
    } else if (e - p >= 4 && !strncmp(p, "true", 4)) { v.t = J::Num; v.num = 1; p += 4; }
    else if (e - p >= 5 && !strncmp(p, "false", 5)) { v.t = J::Num; v.num = 0; p += 5; }
    else if (e - p >= 4 && !strncmp(p, "null", 4)) { p += 4; }
    else ok = false;
    --depth; return ok;
  }
};

std::string sha256Hex(const std::string& s) {
  struct AVSHA* h = av_sha_alloc();
  if (!h) return "";
  uint8_t d[32];
  av_sha_init(h, 256); av_sha_update(h, (const uint8_t*)s.data(), (unsigned)s.size()); av_sha_final(h, d);
  av_free(h);
  static const char* hex = "0123456789abcdef";
  std::string r;
  for (uint8_t b : d) { r += hex[b >> 4]; r += hex[b & 15]; }
  return r;
}

}  // namespace

bool sponsorLookup(Net& net, const std::string& videoId, const std::string& categories, std::string& text, std::string& err) {
  text.clear(); err.clear();
  std::string url = "https://sponsor.ajay.app/api/skipSegments/" + sha256Hex(videoId).substr(0, 5) + "?";
  for (size_t i = 0; i <= categories.size();) {   // repeated parameters, as the API documents
    size_t j = categories.find(',', i); if (j == std::string::npos) j = categories.size();
    const std::string c = categories.substr(i, j - i);
    if (!c.empty() && c.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == std::string::npos) url += "category=" + c + "&";
    i = j + 1;
  }
  url += "actionType=skip&actionType=mute&actionType=full&actionType=poi";
  HttpRequest rq; rq.url = url; rq.timeoutSec = 10; rq.headers = {"user-agent: BoxTube"};
  HttpResponse rs;
  if (!net.perform(rq, rs)) { err = rs.err.empty() ? "no answer" : rs.err; return false; }
  if (rs.status == 404) return true;   // nothing marked for any video with this prefix
  if (rs.status != 200) { err = "SponsorBlock answered " + std::to_string(rs.status); return false; }
  J root; Reader r{rs.body.data(), rs.body.data() + rs.body.size()};
  if (!r.val(root) || root.t != J::Arr) { err = "SponsorBlock: unreadable answer"; return false; }
  struct Seg { double a, b, dur; std::string cat, act; };
  std::vector<Seg> segs;
  for (const J& v : root.arr) {
    const J* id = v.get("videoID"); const J* ss = v.get("segments");
    if (!id || id->str != videoId || !ss || ss->t != J::Arr) continue;
    for (const J& s : ss->arr) {
      const J* seg = s.get("segment"); const J* cat = s.get("category"); const J* act = s.get("actionType"); const J* dur = s.get("videoDuration");
      if (!seg || seg->t != J::Arr || seg->arr.size() < 2 || !cat || cat->t != J::Str || !act || act->t != J::Str) continue;
      segs.push_back({seg->arr[0].num, seg->arr[1].num, dur && dur->t == J::Num ? dur->num : 0, cat->str, act->str});
    }
  }
  std::sort(segs.begin(), segs.end(), [](const Seg& x, const Seg& y) { return x.a < y.a; });
  char line[256];
  for (const Seg& s : segs) {
    if (s.cat.find_first_of("\t\n") != std::string::npos || s.act.find_first_of("\t\n") != std::string::npos) continue;
    snprintf(line, sizeof line, "%.3f\t%.3f\t%s\t%s\t%.3f\n", s.a, s.b, s.cat.c_str(), s.act.c_str(), s.dur);
    text += line;
  }
  return true;
}
