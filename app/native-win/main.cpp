// The Windows player's test window: boxtube_native [--test [--from step]] [--software] [--full] [--bare] [--seconds n] [--seek s] [--still s] [--rate bytes/s] [--speed x] [--live] video [audio]
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <cstdio>
#include <functional>
#include "sound.h"
#include "videoitem.h"

namespace {
struct FileSource : ByteSource {
  FILE* f; int64_t n = 0;
  explicit FileSource(const QString& p) : f(_wfopen(reinterpret_cast<const wchar_t*>(p.utf16()), L"rb")) { if (f) { _fseeki64(f, 0, SEEK_END); n = _ftelli64(f); rewind(f); } }
  ~FileSource() override { if (f) fclose(f); }
  int64_t read(void* b, int64_t k) override { return f ? int64_t(fread(b, 1, size_t(k), f)) : -1; }
  int64_t seek(int64_t p) override { return f && !_fseeki64(f, p, SEEK_SET) ? p : -1; }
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
    {"minimised", 700, [=] { w->showMinimized(); mark(); }, [=] { return p->position() > *t0 + 0.5; }},
    {"restored", 900, [=] { w->showNormal(); mark(); }, plays},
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
    {"half as fast, while it plays", 1500, [=] { p->setSpeed(0.5); mark(); }, [=] { const double d = p->position() - *t0; return d > 0.7 && d < 0.95 && /* (what Windows has is played as it is) */ !p->waiting() && (audio.isEmpty() || p->stats().syncMs < 20); }},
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

int main(int argc, char** argv) {
  QQuickWindow::setDefaultAlphaBuffer(true);
  QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
  QGuiApplication app(argc, argv);
  QStringList a = app.arguments().mid(1);
  auto flag = [&](const char* n) { return a.removeAll(QLatin1String(n)) > 0; };
  auto value = [&](const char* n) { const int i = int(a.indexOf(QLatin1String(n))); if (i < 0 || i + 1 >= a.size()) return 0.0; const double v = a[i + 1].toDouble(); a.remove(i, 2); return v; };
  const bool soft = flag("--software"), full = flag("--full"), bare = flag("--bare"), test = flag("--test"), live = flag("--live");   // live: the file as a broadcast (MPEG-TS, both tracks)
  const double seconds = value("--seconds"), seek = value("--seek"), still = value("--still"), rate = value("--rate"), speed = value("--speed"), first = value("--from");   // still: paused there
  QQmlApplicationEngine engine;
  engine.loadFromModule("BoxTubeNative", "Prototype");
  if (engine.rootObjects().isEmpty() || a.isEmpty()) return 1;
  QObject* w = engine.rootObjects().first(); auto* v = w->findChild<VideoItem*>("video");
  w->setProperty("full", full); w->setProperty("controls", !bare);
  const QString audio = a.value(1);
  if (live) { v->player.software = soft; v->player.openLive(rate > 0 ? [&]() -> std::unique_ptr<ByteSource> { auto s = std::make_unique<SlowSource>(a[0]); s->rate = rate; return s; }() : std::make_unique<FileSource>(a[0])); }
  else {
  v->player.software = soft; if (speed > 0) v->player.setSpeed(speed); v->player.open(a[0] == "-" ? nullptr : rate > 0 ? [&]() -> std::unique_ptr<ByteSource> { auto s = std::make_unique<SlowSource>(a[0]); s->rate = rate; return s; }() : std::make_unique<FileSource>(a[0]), audio.isEmpty() ? nullptr : std::make_unique<FileSource>(audio), still, still > 0);
  }
  if (test) selfTest(qobject_cast<QQuickWindow*>(w), v, a[0], audio, int(first), live);
  if (seek > 0) QTimer::singleShot(3000, v, [=] { v->player.seek(seek); });
  if (seconds > 0) {
    auto say = [v] { const auto s = v->player.stats(); printf("%s  refreshes %lld\n", qPrintable(v->line()), (long long)s.refreshes); fflush(stdout); };
    for (int k = 1; k < int(seconds); k++) QTimer::singleShot(k * 1000, v, say);
    QTimer::singleShot(int(seconds * 1000), v, [=] { say(); QCoreApplication::quit(); });
  }
  return app.exec();
}
