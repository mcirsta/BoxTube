// The Linux player's test window: boxtube_native [--test [--from step]] [--mute] [--colours] [--resize] [--software] [--full] [--bare] [--seconds n] [--seek s] [--still s] [--rate bytes/s] [--speed x] [--live] video [audio]
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <cstdio>
#include <functional>
#include "sound.h"
#include "videoitem.h"
#include "glvideo.h"
#include "wayland.h"
#include <GLES3/gl3.h>
#include <cmath>
#include <thread>

namespace {
struct FileSource : ByteSource {
  FILE* f; int64_t n = 0;
  explicit FileSource(const QString& p) : f(fopen(p.toUtf8().constData(), "rb")) { if (f) { fseeko(f, 0, SEEK_END); n = ftello(f); rewind(f); } }
  ~FileSource() override { if (f) fclose(f); }
  int64_t read(void* b, int64_t k) override { return f ? int64_t(fread(b, 1, size_t(k), f)) : -1; }
  int64_t seek(int64_t p) override { return f && !fseeko(f, p, SEEK_SET) ? p : -1; }
  int64_t size() override { return n; }
};
struct SlowSource : FileSource {   // --rate: as a network that brings so many bytes a second
  using FileSource::FileSource; double rate = 0, got = 0; std::atomic<bool> stop{false}; std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
  int64_t read(void* b, int64_t k) override {
    while (!stop && got > rate * (1 + std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count())) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const int64_t r = stop ? -1 : FileSource::read(b, std::min<int64_t>(k, 32768)); if (r > 0) got += double(r); return r;
  }
  void cancel() override { stop = true; }
};

// Steps on the player, one after the other, each looked at after a while. The file: at least 10 s, 24 pictures a second or more.
struct Step { const char* name; int ms; std::function<void()> act; std::function<bool()> ok; };
void selfTest(QQuickWindow* w, VideoItem* v, const QString& file, const QString& audio, int from, bool live) {
  auto sound = [=] { return audio.isEmpty() ? nullptr : std::make_unique<FileSource>(audio); };
  auto* p = &v->player; auto* t0 = new double(0); auto* shown = new int(0); auto* page = w->findChild<QQuickItem*>("page");
  auto mark = [=] { *t0 = p->position(); *shown = p->stats().shown; };
  auto plays = [=] { const auto s = p->stats(); return !p->waiting() && p->position() > *t0 + 0.3 && s.shown > *shown + 5 && p->error().empty(); };
  auto near = [=](double a, double b) { return p->position() >= a && p->position() <= b && !p->waiting(); };
  auto* steps = new QList<Step>{
    {"starts and plays", 1500, mark, plays},
    {"paused, it stands", 700, [=] { p->setPaused(true); mark(); }, [=] { return p->position() - *t0 < 0.05 && p->stats().shown <= *shown + 1; }},
    {"goes on", 700, [=] { mark(); p->setPaused(false); }, plays},
    {"sought on", 1200, [=] { p->seek(6); }, [=] { return near(6.2, 7.3); }},
    {"sought back, paused: the picture there", 1000, [=] { p->setPaused(true); p->seek(2); }, [=] { return near(1.99, 2.06); }},
    {"goes on from there", 700, [=] { mark(); p->setPaused(false); }, plays},
    {"twenty seeks at once", 1500, [=] { for (int i = 0; i < 20; i++) p->seek(1 + i % 7); }, [=] { return near(6.2, 7.6); }},
    {"hidden, it goes on without drawing", 800, [=] { v->setVisible(false); mark(); }, [=] { return p->position() > *t0 + 0.6; }},
    {"shown again", 700, [=] { v->setVisible(true); mark(); }, plays},
    {"scrolled out of sight and back", 900, [=] { p->seek(1); page->setProperty("contentY", 1200); QTimer::singleShot(400, page, [=] { page->setProperty("contentY", 0); mark(); }); }, plays},
    {"the window made smaller", 700, [=] { w->resize(900, 700); mark(); }, plays},
    {"full screen, controls", 900, [=] { w->setProperty("full", true); mark(); }, plays},
    {"full screen, the video alone", 700, [=] { w->setProperty("controls", false); mark(); }, plays},
    {"the controls again", 500, [=] { w->setProperty("controls", true); mark(); }, plays},
    {"back in the window", 900, [=] { w->setProperty("full", false); mark(); }, plays},
    {"the window hidden", 700, [=] { w->hide(); mark(); }, [=] { return p->position() > *t0 + 0.5; }},
    {"shown again, on another surface", 900, [=] { w->show(); mark(); }, plays},
    {"another file while it plays", 1500, [=] { p->open(std::make_unique<FileSource>(file), sound(), 3, false, true); mark(); }, [=] { return near(3.3, 4.6); }},
    {"closed", 300, [=] { p->close(); }, [=] { return p->stats().queued == 0; }},
    {"opened and closed twenty times", 1500, [=] { for (int i = 0; i < 20; i++) p->open(std::make_unique<FileSource>(file), sound(), i % 5); }, [=] { return near(4.2, 5.7); }},
    {"sought past the end: ended", 1500, [=] { p->seek(1e6); }, [=] { return p->ended(); }},
    {"from the end, played again", 1000, [=] { p->setPaused(false); mark(); *t0 = 0; }, [=] { return near(0.4, 1.1); }},
    {"the sound's device changes: it goes on", 1000, [=] { p->sound().changeDevice(); mark(); }, [=] { const auto s = p->stats(); return plays() && (audio.isEmpty() || (s.sound && s.syncMs < 20)); }},
    {"no sound device: the picture goes on", 1500, [=] { p->sound().loseDevice(true); mark(); }, [=] { return plays() && !p->stats().sound; }},
    {"a device again: the sound joins", 1500, [=] { p->sound().loseDevice(false); mark(); }, [=] { const auto s = p->stats(); return plays() && (audio.isEmpty() || (s.sound && s.syncMs < 20)); }},
    {"the graphics card opened again", 1500, [=] { *t0 = p->position(); *shown = p->stats().devices; p->loseCard(); }, [=] { return p->stats().devices == *shown + 1 && p->position() > *t0 + 0.5 && !p->waiting() && p->error().empty(); }},
    {"a picture on, and back", 900, [=] { p->setPaused(true); *t0 = p->position(); p->step(1); QTimer::singleShot(400, page, [=] { p->step(-1); }); }, [=] { return std::abs(p->position() - *t0) < 0.05 && !p->waiting(); }},
    {"twice as fast", 1500, [=] { p->setPaused(false); p->seek(2); p->setSpeed(2); }, [=] { return near(4, 5.1) && (audio.isEmpty() || p->stats().syncMs < 20); }},
    {"half as fast, while it plays", 1500, [=] { p->setSpeed(0.5); mark(); }, [=] { const double d = p->position() - *t0; return d > 0.7 && d < 0.95 && /* (what PipeWire has is played as it is) */ !p->waiting() && (audio.isEmpty() || p->stats().syncMs < 20); }},
    {"sought, paused and on at 1.5", 1500, [=] { p->setSpeed(1.5); p->setPaused(true); p->seek(3); p->setPaused(false); }, [=] { return near(4.6, 5.4) && (audio.isEmpty() || p->stats().syncMs < 20); }},
    {"another device at 1.5", 1000, [=] { p->sound().changeDevice(); mark(); }, [=] { return plays() && (audio.isEmpty() || p->stats().syncMs < 20); }},
    {"back to 1", 1000, [=] { p->setSpeed(1); mark(); }, [=] { const double d = p->position() - *t0; return d > 0.9 && d < 1.1 && (audio.isEmpty() || p->stats().syncMs < 20); }},
    {"twenty changes of speed", 1500, [=] { for (int i = 0; i < 20; i++) QTimer::singleShot(i * 30, page, [=] { p->setSpeed(i % 2 ? 1 : 0.25 + (i % 8) * 0.25); }); mark(); }, [=] { return plays() && (audio.isEmpty() || p->stats().syncMs < 20); }},
    {"looping, over the end", 2000, [=] { p->setLoop(true); p->setSpeed(1.25); p->seek(1e6); mark(); }, [=] { return near(0.5, 2.6) && !p->paused(); }},
    {"and at 1 again", 700, [=] { p->setLoop(false); p->setSpeed(1); mark(); }, plays},
    {"sought back and on", 1200, [=] { p->setPaused(false); p->seek(1); }, [=] { return near(1.2, 2.3) && !p->ended(); }},
  };
  // A recorded piece of a broadcast, 25 s or more.
  auto synced = [=] { const auto s = p->stats(); return s.sound && s.syncMs < 20; }; auto again = [=] { p->openLive(std::make_unique<FileSource>(file)); mark(); };
  if (live) *steps = {
    {"joined, it plays", 2000, mark, [=] { return plays() && synced() && p->duration() == 0; }},
    {"paused, it stands", 1500, [=] { p->setPaused(true); mark(); }, [=] { return p->position() - *t0 < 0.05; }},
    {"goes on from there", 1000, [=] { mark(); p->setPaused(false); }, [=] { return plays() && p->position() < *t0 + 1.1; }},
    {"no seeking, no steps", 700, [=] { mark(); p->seek(1); p->seek(1e6); p->step(-1); p->setPaused(false); }, [=] { return plays() && p->position() < *t0 + 0.8; }},
    {"the sound's device changes", 1000, [=] { p->sound().changeDevice(); mark(); }, [=] { return plays() && synced(); }},
    {"the graphics card opened again: on at the next key picture", 3000, [=] { *t0 = p->position(); *shown = p->stats().devices; p->loseCard(); }, [=] { return p->stats().devices == *shown + 1 && p->position() > *t0 + 0.5 && !p->waiting() && p->error().empty() && synced(); }},
    {"joined again while it plays", 2000, again, [=] { return plays() && synced(); }},
    {"joined and left twenty times", 2000, [=] { for (int i = 0; i < 20; i++) again(); }, plays},
    {"joined paused: the picture there", 1000, [=] { p->openLive(std::make_unique<FileSource>(file), true); }, [=] { return p->started() && p->paused() && p->position() < 0.6 && p->stats().shown == 1; }},
    {"a video after it", 1500, [=] { p->open(std::make_unique<FileSource>(audio), nullptr, 3); }, [=] { return near(3.3, 4.6) && p->duration() > 0; }},
    {"and the broadcast again", 2000, again, [=] { return plays() && synced() && p->duration() == 0; }},
  };
  auto* n = new int(from); auto* bad = new int(0); auto* next = new std::function<void()>;
  *next = [=] {
    if (*n == steps->size()) { printf("%s\n%s\n", qPrintable(v->line()), *bad ? "FAILED" : "all passed"); fflush(stdout); QCoreApplication::exit(*bad ? 1 : 0); return; }
    const Step& s = steps->at(*n); s.act();
    QTimer::singleShot(s.ms, Qt::PreciseTimer, v, [=] { const Step& s = steps->at(*n); const bool ok = s.ok(); *bad += !ok; printf("%s %s (at %.2f s%s, shown %d)\n", ok ? "ok  " : "FAIL", s.name, p->position(), p->waiting() ? ", waiting" : "", p->stats().shown); fflush(stdout); ++*n; (*next)(); });
  };
  (*next)();
}
}

// Pictures of one colour through the shader, against figures worked out here from the standards' formulas.
namespace {
struct Rgb { double r, g, b; };
double pqOf(double l) { const double p = std::pow(std::clamp(l / 10000, 0.0, 1.0), 2610.0 / 16384); return std::pow((3424.0 / 4096 + 2413.0 / 128 * p) / (1 + 2392.0 / 128 * p), 2523.0 / 32); }
double lightOfPq(double e) { const double p = std::pow(std::clamp(e, 0.0, 1.0), 32 / 2523.0); return 10000 * std::pow(std::max(p - 3424.0 / 4096, 0.0) / (2413.0 / 128 - 2392.0 / 128 * p), 16384 / 2610.0); }
Rgb expected(const Picture& p, int y, int u, int v, double peak) {
  double kr = 0.2126, kb = 0.0722;
  if (p.matrix == AVCOL_SPC_SMPTE170M) { kr = 0.299; kb = 0.114; } else if (p.matrix == AVCOL_SPC_BT2020_NCL) { kr = 0.2627; kb = 0.0593; }
  const double s = 1 << (p.bits - 8), top = (1 << p.bits) - 1, Y = p.full ? y / top : (y / s - 16) / 219, U = (u / s - 128) / (p.full ? top / s : 224), V = (v / s - 128) / (p.full ? top / s : 224);
  Rgb o{Y + 2 * (1 - kr) * V, Y - (2 * kb * (1 - kb) * U + 2 * kr * (1 - kr) * V) / (1 - kr - kb), Y + 2 * (1 - kb) * U};
  double* c[3] = {&o.r, &o.g, &o.b};
  if (!p.hdr()) { for (double* x : c) *x = std::clamp(*x, 0.0, 1.0); return o; }
  if (p.transfer == AVCOL_TRC_SMPTE2084) for (double* x : c) *x = lightOfPq(*x);
  else { for (double* x : c) { *x = std::clamp(*x, 0.0, 1.0); *x = *x <= 0.5 ? *x * *x / 3 : (std::exp((*x - 0.55991073) / 0.17883277) + 0.28466892) / 12; } const double k = 1000 * std::pow(std::max(0.2627 * o.r + 0.6780 * o.g + 0.0593 * o.b, 1e-6), 0.2); for (double* x : c) *x *= k; }
  const double from = pqOf(p.transfer == AVCOL_TRC_SMPTE2084 && p.peak > 0 ? std::clamp(p.peak, 203.0, 10000.0) : 1000), to = pqOf(peak > 0 ? peak : 203), m = std::max({o.r, o.g, o.b, 1e-4});
  const double high = to / from, knee = 1.5 * high - 0.5, e = std::min(pqOf(m) / from, 1.0);
  if (high < 1 && e > knee) { const double t = (e - knee) / (1 - knee), k = lightOfPq(((2 * t * t * t - 3 * t * t + 1) * knee + (t * t * t - 2 * t * t + t) * (1 - knee) + (3 * t * t - 2 * t * t * t) * high) * from) / m; for (double* x : c) *x *= k; }
  if (peak > 0) { for (double* x : c) *x = pqOf(*x); return o; }
  Rgb n{1.6605 * o.r - 0.5876 * o.g - 0.0728 * o.b, -0.1246 * o.r + 1.1329 * o.g - 0.0083 * o.b, -0.0182 * o.r - 0.1006 * o.g + 1.1187 * o.b};
  for (double* x : {&n.r, &n.g, &n.b}) *x = std::pow(std::clamp(*x / 203, 0.0, 1.0), 1 / 2.2);
  return n;
}
int checkColours() {
  Way* way = Way::get(); GLVideo shows; std::string why; if (!way || !shows.open(way->display, why)) { printf("FAIL no graphics: %s\n", why.c_str()); return 1; }
  struct Kind { const char* name; int bits, matrix, transfer; bool full; double file, peak; };
  const Kind kinds[] = {{"BT.709", 8, AVCOL_SPC_BT709, AVCOL_TRC_BT709, false, 0, 0}, {"BT.601", 8, AVCOL_SPC_SMPTE170M, AVCOL_TRC_BT709, false, 0, 0}, {"BT.709, all levels", 8, AVCOL_SPC_BT709, AVCOL_TRC_BT709, true, 0, 0}, {"BT.709, 10 bits", 10, AVCOL_SPC_BT709, AVCOL_TRC_BT709, false, 0, 0},
    {"PQ, fitted", 10, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_SMPTE2084, false, 1000, 0}, {"PQ of 4000, fitted", 10, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_SMPTE2084, false, 4000, 0}, {"PQ, to 600", 10, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_SMPTE2084, false, 1000, 600}, {"HLG, fitted", 10, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_ARIB_STD_B67, false, 0, 0}, {"HLG, to 1000", 10, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_ARIB_STD_B67, false, 0, 1000}};
  const int looks[][3] = {{16, 128, 128}, {235, 128, 128}, {126, 128, 128}, {63, 102, 240}, {173, 42, 26}, {32, 240, 118}, {188, 154, 16}, {100, 90, 160}, {200, 120, 140}, {60, 140, 120}, {150, 128, 128}};
  GLuint image, frame; glGenTextures(1, &image); glBindTexture(GL_TEXTURE_2D, image); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGB10_A2, 64, 64); glGenFramebuffers(1, &frame); glBindFramebuffer(GL_FRAMEBUFFER, frame); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image, 0);
  int bad = 0, n = 0; double worst = 0;
  const auto pictureOf = [](const Kind& k, int y, int u, int v, int split) {   // split: the lower half has that brightness
    auto mem = std::make_shared<std::vector<uint16_t>>(64 * 64 * 3); Picture p; p.width = p.height = 64; p.bits = k.bits; p.matrix = k.matrix; p.transfer = k.transfer; p.full = k.full; p.peak = k.file;
    if (k.transfer != AVCOL_TRC_BT709) p.primaries = AVCOL_PRI_BT2020;
    for (int i = 0; i < 3; i++) { auto* at = mem->data() + 64 * 64 * i; const int w = i ? 32 : 64; for (int l = 0; l < w; l++) for (int x = 0; x < w; x++) { const int s = i == 0 ? (split >= 0 && l >= 32 ? split : y) : i == 1 ? u : v; if (k.bits > 8) at[l * w + x] = uint16_t(s); else reinterpret_cast<uint8_t*>(at)[l * w + x] = uint8_t(s); } p.plane[i] = reinterpret_cast<uint8_t*>(at); p.stride[i] = w * (k.bits > 8 ? 2 : 1); }
    p.hold = mem; return p;
  };
  const auto bring = [&](Picture p) { std::shared_ptr<CardPicture> c; std::thread([&] { if (shows.enter()) c = shows.bring(std::move(p)); GLVideo::leave(); }).join(); return c; };   // as the player: another thread, another context
  const auto read = [](int x, int y) { GLuint v = 0; glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, &v); return Rgb{(v & 1023) / 1023.0, (v >> 10 & 1023) / 1023.0, (v >> 20 & 1023) / 1023.0}; };
  for (const Kind& k : kinds) for (const auto& l : looks) {
    const int s = 1 << (k.bits - 8); const auto c = bring(pictureOf(k, l[0] * s, l[1] * s, l[2] * s, -1)); if (!c) { printf("FAIL %s: not brought to the card\n", k.name); return 1; }
    for (int size : {64, 40, 23}) {   // as it is, and made smaller
      shows.draw(size, size, c.get(), k.peak); const Rgb got = read(size / 2, size / 2), want = expected(c->picture, l[0] * s, l[1] * s, l[2] * s, k.peak);
      const double off = std::max({std::abs(got.r - want.r), std::abs(got.g - want.g), std::abs(got.b - want.b)}); worst = std::max(worst, off); n++;
      if (off > 0.004) { bad++; printf("FAIL %s %d,%d,%d at %d: %.3f %.3f %.3f, not %.3f %.3f %.3f\n", k.name, l[0], l[1], l[2], size, got.r, got.g, got.b, want.r, want.g, want.b); }
    }
  }
  const auto c = bring(pictureOf(kinds[0], 235, 128, 128, 16)); shows.draw(64, 64, c.get());   // the right way up: OpenGL's first line is the lowest
  if (read(32, 60).g < 0.9 || read(32, 4).g > 0.1) { bad++; printf("FAIL upside down\n"); }
  shows.draw(64, 32, c.get()); if (read(4, 28).g > 0.02 || read(32, 28).g < 0.9) { bad++; printf("FAIL not in the middle, black beside it\n"); }
  printf("%d colours, the worst off by %.4f\n%s\n", n, worst, bad ? "FAILED" : "all passed"); return bad ? 1 : 0;
}
}

int main(int argc, char** argv) {
  QQuickWindow::setDefaultAlphaBuffer(true);
  qputenv("QT_QPA_PLATFORM", "wayland");
  QGuiApplication app(argc, argv);
  QStringList a = app.arguments().mid(1);
  auto flag = [&](const char* n) { return a.removeAll(QLatin1String(n)) > 0; };
  auto value = [&](const char* n) { const int i = int(a.indexOf(QLatin1String(n))); if (i < 0 || i + 1 >= a.size()) return 0.0; const double v = a[i + 1].toDouble(); a.remove(i, 2); return v; };
  const bool soft = flag("--software"), full = flag("--full"), bare = flag("--bare"), test = flag("--test"), live = flag("--live"), mute = flag("--mute"), colours = flag("--colours"), resize = flag("--resize");   // live: the file as a broadcast (MPEG-TS, both tracks)
  const double seconds = value("--seconds"), seek = value("--seek"), still = value("--still"), rate = value("--rate"), speed = value("--speed"), first = value("--from");   // still: paused there
  if (colours) return checkColours();
  QQmlApplicationEngine engine;
  engine.loadFromModule("BoxTubeNative", "Prototype");
  if (engine.rootObjects().isEmpty() || a.isEmpty()) return 1;
  QObject* w = engine.rootObjects().first(); auto* v = w->findChild<VideoItem*>("video");
  w->setProperty("full", full); w->setProperty("controls", !bare);
  const QString audio = a.value(1);
  if (mute) v->player.setVolume(0, true);
  if (live) { v->player.software = soft; v->player.openLive(rate > 0 ? [&]() -> std::unique_ptr<ByteSource> { auto s = std::make_unique<SlowSource>(a[0]); s->rate = rate; return s; }() : std::make_unique<FileSource>(a[0])); }
  else {
  v->player.software = soft; if (speed > 0) v->player.setSpeed(speed); v->player.open(a[0] == "-" ? nullptr : rate > 0 ? [&]() -> std::unique_ptr<ByteSource> { auto s = std::make_unique<SlowSource>(a[0]); s->rate = rate; return s; }() : std::make_unique<FileSource>(a[0]), audio.isEmpty() ? nullptr : std::make_unique<FileSource>(audio), still, still > 0);
  }
  if (test) selfTest(qobject_cast<QQuickWindow*>(w), v, a[0], audio, int(first), live);
  if (resize) QTimer::singleShot(2500, w, [=] { static_cast<QQuickWindow*>(w)->resize(1000, 620); });
  if (seek > 0) QTimer::singleShot(3000, v, [=] { v->player.seek(seek); });
  if (seconds > 0) {
    auto say = [v] { const auto s = v->player.stats(); printf("%s  refreshes %lld\n", qPrintable(v->line()), (long long)s.refreshes); fflush(stdout); };
    for (int k = 1; k < int(seconds); k++) QTimer::singleShot(k * 1000, v, say);
    QTimer::singleShot(int(seconds * 1000), v, [=] { say(); QCoreApplication::quit(); });
  }
  return app.exec();
}
