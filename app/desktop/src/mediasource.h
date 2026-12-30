// What a player of our own needs of the app: the core's streams as its ByteSource, and subtitles taken apart. The same code
// as in playeritem_mac.cpp, which is to use this once it can be built and tried there. Include the player's header first.
#pragma once
#include <QRegularExpression>
#include <QStringList>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>
#include "playeritem.h"
#include "playing.h"

struct Cue { double start, end; QString text; };
inline std::vector<Cue> parseWebVtt(const QByteArray& vtt) {
  static const QRegularExpression times("^(?:(\\d+):)?(\\d+):(\\d+)[.,](\\d+)\\s+-->\\s+(?:(\\d+):)?(\\d+):(\\d+)[.,](\\d+)"), tags("<[^>]*>");
  std::vector<Cue> out; Cue cue; QStringList text; bool in = false;
  auto done = [&] { if (in && !text.isEmpty()) { cue.text = text.join('\n'); out.push_back(cue); } in = false; text.clear(); };
  for (QString line : QString::fromUtf8(vtt).split('\n')) {
    if (line.endsWith('\r')) line.chop(1);
    const QRegularExpressionMatch m = times.match(line);
    if (m.hasMatch()) {
      done(); in = true;
      auto at = [&m](int i) { return m.captured(i).toDouble() * 3600 + m.captured(i + 1).toDouble() * 60 + m.captured(i + 2).toDouble() + ("0." + m.captured(i + 3)).toDouble(); };
      cue.start = at(1); cue.end = at(5);
    }
    else if (line.isEmpty()) done();   // (a line of one space is a blank line of the cue)
    else if (in) {
      line.remove(tags);
      line.replace("&lt;", "<").replace("&gt;", ">").replace("&nbsp;", QChar(0xa0)).replace("&lrm;", "").replace("&rlm;", "").replace("&quot;", "\"").replace("&#39;", "'").replace("&amp;", "&");
      if (!line.trimmed().isEmpty()) text << line.trimmed();
    }
  }
  done();
  return out;
}

// A stream of the core's. Opening one can wait for the network (a SABR session), so it is done on a thread of its own, which
// a player being closed does not wait for.
struct Opening {
  std::shared_ptr<Playing> p; std::shared_ptr<NetStats> net;   // net: video streams
  std::mutex m; std::condition_variable cv;
  bt_stream* s = nullptr; bool done = false, cancelled = false;
  ~Opening() { if (!s) return; if (net) net->remove(s); bt_stream_close(s); }
  void openLive(int maxHeight) { opened(bt_live_open(PlayerItem::core(), p->video, maxHeight)); }
  void open(bool video, long long ahead) {
    { std::lock_guard<std::mutex> g(m); if (cancelled) { done = true; return; } }
    const bt_format *v = bt_video_format(p->video, p->videoIndex), *a = bt_video_format(p->video, p->audioIndex);
    opened(p->sabr ? bt_sabr_stream_open(PlayerItem::core(), p->video, v, a, video ? 0 : 1, ahead) : bt_stream_open(PlayerItem::core(), p->video, video ? v : a, ahead));
  }
  void opened(bt_stream* got) {
    if (!got) qWarning("media stream: %s", bt_last_error(PlayerItem::core()));
    else if (net) net->add(got);
    { std::lock_guard<std::mutex> g(m); s = got; done = true; if (s && cancelled) bt_stream_cancel(s); }
    cv.notify_all();
  }
};
struct CoreSource : ByteSource {
  std::shared_ptr<Opening> o;
  explicit CoreSource(std::shared_ptr<Opening> x) : o(std::move(x)) {}
  ~CoreSource() override { cancel(); }
  bt_stream* stream() { std::unique_lock<std::mutex> g(o->m); o->cv.wait(g, [this] { return o->done || o->cancelled; }); return o->cancelled ? nullptr : o->s; }
  int64_t read(void* b, int64_t n) override {
    bt_stream* s = stream();
    const long long r = s ? bt_stream_read(s, b, n) : -1;
    if (r < 0 && s) qWarning("media read failed: %s", bt_last_error(PlayerItem::core()));
    return r;
  }
  int64_t seek(int64_t at) override { bt_stream* s = stream(); return s ? bt_stream_seek(s, at) : -1; }
  int64_t size() override { bt_stream* s = stream(); return s ? bt_stream_size(s) : -1; }
  void cancel() override { { std::lock_guard<std::mutex> g(o->m); if (o->cancelled) return; o->cancelled = true; if (o->s) bt_stream_cancel(o->s); } o->cv.notify_all(); }
};
