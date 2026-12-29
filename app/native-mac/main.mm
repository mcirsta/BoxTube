// The prototype of the native player.   BoxTubeNative <video id> [max height] | BoxTubeNative --files <video> <sound or ->
// --live <file.ts>: read it as a broadcast; --muted; --software: no hardware decoding; --log: the figures once a second. --test: plays, seeks and changes speed by itself, muted, prints what happened and ends.
#include <atomic>
#include <chrono>
#include <thread>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QDir>
#include <QtQml/qqmlextensionplugin.h>
#include <cstdio>
#include <cmath>
#include <thread>
#include "boxtube.h"
#include "nativevideoitem.h"

namespace {
struct FileSource : ByteSource {
  FILE* f; int64_t n = 0;
  explicit FileSource(const QString& p) : f(fopen(p.toUtf8().constData(), "rb")) { if (f) { fseeko(f, 0, SEEK_END); n = ftello(f); rewind(f); } }
  ~FileSource() override { if (f) fclose(f); }
  int64_t read(void* b, int64_t k) override { return f ? int64_t(fread(b, 1, size_t(k), f)) : -1; }
  int64_t seek(int64_t p) override { return f && !fseeko(f, p, SEEK_SET) ? p : -1; }
  int64_t size() override { return n; }
};
struct Video { bt_video* v = nullptr; ~Video() { if (v) bt_video_free(v); } };
struct CoreSource : ByteSource {
  std::shared_ptr<Video> v; bt_stream* s;
  CoreSource(std::shared_ptr<Video> video, bt_stream* stream) : v(std::move(video)), s(stream) {}
  ~CoreSource() override { bt_stream_close(s); }
  int64_t read(void* b, int64_t k) override { return bt_stream_read(s, b, k); }
  int64_t seek(int64_t p) override { return bt_stream_seek(s, p); }
  int64_t size() override { return bt_stream_size(s); }
  void cancel() override { bt_stream_cancel(s); }
};

void openId(NativeVideoItem* item, const QString& id, int maxHeight) {
  item->setStatus("Opening…");
  std::thread([=] {
    static const QByteArray root = BT_ROOT, data = QDir(BT_ROOT).filePath("build/native-mac/data").toUtf8();
    QDir().mkpath(data);
    bt_config cfg{}; cfg.root_dir = root.constData(); cfg.data_dir = data.constData(); cfg.no_reports = 1;
    cfg.log = [](void*, const char* l) { fprintf(stderr, "core: %s\n", l); };
    bt_core* c = bt_open(&cfg);
    auto say = [=](const QString& s) { QMetaObject::invokeMethod(item, [=] { item->setStatus(s); }); };
    auto v = std::make_shared<Video>();
    if (!c || bt_resolve(c, id.toUtf8().constData(), nullptr, &v->v)) { say(QString("Cannot open: ") + (c ? bt_last_error(c) : "no core")); return; }
    const bt_format *video = nullptr, *sound = nullptr;
    for (int i = 0; i < bt_video_format_count(v->v); i++) {
      const bt_format* f = bt_video_format(v->v, i);
      if (f->content_length <= 0 || strchr(f->codecs, ',')) continue;
      if ((!strcmp(f->codecs, "vp9") || !strncmp(f->codecs, "vp09.00.", 8)) && f->height <= maxHeight && (!video || f->height > video->height || (f->height == video->height && f->fps > video->fps))) video = f;
      if (!strncmp(f->mime, "audio/", 6) && f->audio_track < 2 && (!sound || f->bitrate > sound->bitrate)) sound = f;
    }
    if (!video || !sound) { say("No 8-bit VP9 picture with sound in this video"); return; }
    fprintf(stderr, "playing itag %d %s %s, sound itag %d %s\n", video->itag, video->quality, video->codecs, sound->itag, sound->codecs);
    bt_stream *a = bt_stream_open(c, v->v, video, 8 << 20), *b = bt_stream_open(c, v->v, sound, 0);
    if (!a || !b) { say(QString("No stream: ") + bt_last_error(c)); if (a) bt_stream_close(a); if (b) bt_stream_close(b); return; }
    auto* va = new CoreSource(v, a); auto* so = new CoreSource(v, b);
    const QString title = bt_video_field(v->v, "title");
    QMetaObject::invokeMethod(item, [=] { item->openWith(std::unique_ptr<ByteSource>(va), std::unique_ptr<ByteSource>(so), title); });
  }).detach();
}

// The test: each step waits, then checks where playback is.
void selfTest(NativeVideoItem* v) {
  struct Step { const char* name; int ms; std::function<void()> act; std::function<bool()> ok; };
  static double at = 0, stepped = 0; static int n = 0, bad = 0; static std::vector<Step> steps;
  auto near = [v](double want, double tol) { return std::fabs(v->position() - want) <= tol; };
  steps = {
    {"starts", 3000, [] {}, [=] { return !v->waiting() && v->position() > 1; }},
    {"runs at the clock's speed", 2000, [=] { at = v->position(); }, [=] { return near(at + 2, 0.15); }},
    {"seek to 15 s", 1500, [=] { v->seek(15); }, [=] { return !v->waiting() && v->position() > 15.3 && v->position() < 16.6; }},
    {"pause", 700, [=] { v->setPaused(true); at = v->position(); }, [=] { return near(at, 0.05); }},
    {"seek while paused", 1000, [=] { v->seek(7.3); }, [=] { return !v->waiting() && near(7.3, 0.01) && v->player().stats().videoAhead > 0.1; }},
    {"goes on", 1000, [=] { v->setPaused(false); }, [=] { return near(8.3, 0.15); }},
    {"a picture on, a picture back", 900, [=] { v->setPaused(true); QTimer::singleShot(200, v, [=] { at = v->position(); v->player().step(1); }); QTimer::singleShot(500, v, [=] { stepped = v->position() - at; v->player().step(-1); }); }, [=] { return v->paused() && !v->waiting() && stepped > 0.01 && stepped < 0.05 && near(at, 0.005); }},
    {"goes on again", 1000, [=] { v->setPaused(false); at = v->position(); }, [=] { return near(at + 1, 0.15); }},
    {"twice the speed", 1500, [=] { v->setRate(2); at = v->position(); }, [=] { return near(at + 3, 0.25); }},
    {"normal speed", 1000, [=] { v->setRate(1); at = v->position(); }, [=] { return near(at + 1, 0.15); }},
    {"ten quick seeks", 1800, [=] { for (int i = 0; i < 10; i++) v->seek(2 + i * 1.7); }, [=] { return !v->waiting() && v->position() > 17.4 && v->position() < 19.2; }},
    {"plays on", 5000, [=] { at = v->position(); }, [=] { const auto s = v->player().stats(); return near(at + 5, 0.15) && !s.failed && s.decoded > 0 && !s.stalls; }},
  };
  auto next = std::make_shared<std::function<void()>>();
  *next = [=] {
    if (n == int(steps.size())) { printf("%s\n%s\n", qPrintable(v->details()), bad ? "FAILED" : "all passed"); fflush(stdout); QCoreApplication::exit(bad ? 1 : 0); return; }
    steps[n].act();
    QTimer::singleShot(steps[n].ms, Qt::PreciseTimer, v, [=] {
      const bool ok = steps[n].ok(); bad += !ok;
      printf("%s %s (at %.2f s%s)\n", ok ? "ok  " : "FAIL", steps[n].name, v->position(), v->waiting() ? ", waiting" : ""); fflush(stdout); n++; (*next)();
    });
  };
  auto started = std::make_shared<bool>(false); auto tries = std::make_shared<int>(0);
  QObject::connect(v, &NativeVideoItem::tick, v, [=] {
    if (!*started && v->duration() > 0) { *started = true; (*next)(); }
    else if (!*started && ++*tries > 80) { printf("FAIL never started: %s\n", qPrintable(v->status())); QCoreApplication::exit(1); }
  });
}
}

int main(int argc, char** argv) {
  qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
  QQuickWindow::setDefaultAlphaBuffer(true);
  QGuiApplication app(argc, argv);
  QGuiApplication::setApplicationName("BoxTubeNative");
  QStringList args = app.arguments().mid(1);
  const bool test = args.removeAll("--test") > 0, muted = args.removeAll("--muted") > 0, log = args.removeAll("--log") > 0, soft = args.removeAll("--software") > 0;
  QQmlApplicationEngine engine;
  engine.loadFromModule("BoxTubeNative", "Prototype");
  if (engine.rootObjects().isEmpty()) return 1;
  auto* item = engine.rootObjects().first()->findChild<NativeVideoItem*>("video");
  auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
  QObject::connect(w, &QQuickWindow::sceneGraphInitialized, w, [w] { fprintf(stderr, "Qt draws with %s\n", w->rendererInterface()->graphicsApi() == QSGRendererInterface::Metal ? "Metal" : "something else"); }, Qt::DirectConnection);
  item->player().software = soft;
  if (muted || test) item->setMuted(true);
  if (test) selfTest(item);
  if (log) QObject::connect(item, &NativeVideoItem::tick, item, [item] { static int n = 0; if (++n % 4 == 0) { printf("%.2f %s\n", item->position(), qPrintable(item->details())); fflush(stdout); } });
  if (args.size() == 3 && args[0] == "--files") item->openWith(std::make_unique<FileSource>(args[1]), args[2] == "-" ? nullptr : std::make_unique<FileSource>(args[2]), QFileInfo(args[1]).fileName());
  else if (args.size() == 2 && args[0] == "--live") {   // arriving no faster than a broadcast would
    struct Paced : FileSource {
      using FileSource::FileSource; std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now(); int64_t got = 0; std::atomic<bool> stop{false};
      const int64_t rate = qEnvironmentVariableIntValue("LIVE_RATE");   // bytes a second; 0: at once
      int64_t read(void* b, int64_t k) override {
        while (rate && !stop && got > rate * (3 + std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count())) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (stop) return -1;
        const int64_t r = FileSource::read(b, std::min<int64_t>(k, 65536)); if (r > 0) got += r; return r;
      }
      void cancel() override { stop = true; }
    };
    item->player().openLive(std::make_unique<Paced>(args[1])); item->setMuted(item->muted());
  }
  else openId(item, args.value(0, "dQw4w9WgXcQ"), args.value(1, "1080").toInt());
  const int rc = app.exec();
  item->player().close();
  return rc;
}
