#include "downloads.h"
#include "mpvitem.h"
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <cstdlib>
#include <cstring>
#include <map>
#include <thread>

Downloads* Downloads::s_instance = nullptr;

Downloads::Downloads(QObject* parent) : QObject(parent) {
  s_instance = this;
  m_autoSave = QSettings().value("downloads/autoSave", false).toBool();
}

void Downloads::setAutoSave(bool on) {
  if (on == m_autoSave) return;
  m_autoSave = on;
  QSettings().setValue("downloads/autoSave", on);
  emit settingsChanged();
}

QString Downloads::autoFolder() const {
  QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
  if (dir.isEmpty()) dir = QDir::homePath();
  return QDir::toNativeSeparators(dir + QStringLiteral("/BoxTube"));
}
Downloads::~Downloads() { if (m_cancel) *m_cancel = true; if (s_instance == this) s_instance = nullptr; }

namespace {
QString codecName(const char* c) {
  const QString s = QString::fromUtf8(c);
  if (s.startsWith("avc1")) return QStringLiteral("H.264");
  if (s.startsWith("vp9") || s.startsWith("vp09")) return QStringLiteral("VP9");
  if (s.startsWith("av01")) return QStringLiteral("AV1");
  if (s.startsWith("opus")) return QStringLiteral("Opus");
  if (s.startsWith("mp4a")) return QStringLiteral("AAC");
  return s.section('.', 0, 0);
}
bool has(const char* s, const char* part) { return s && strstr(s, part) != nullptr; }
}  // namespace

void Downloads::setVideo(std::shared_ptr<bt_video> video, const QString& audioLanguage, bool live) {
  if (video == m_video) return;
  m_video = std::move(video);
  m_choices.clear(); m_choiceList.clear();
  if (m_video && !live) {
    const bt_video* v = m_video.get();
    const double secs = atof(bt_video_field(v, "length_seconds"));
    auto bytes = [secs](const bt_format* f) { return f->content_length > 0 ? double(f->content_length) : f->bitrate * secs / 8; };
    // The audio: the best AAC and the best Opus of the track playing (the original when nothing plays yet).
    int aac = -1, opus = -1;
    for (int i = 0; i < bt_video_format_count(v); i++) {
      const bt_format* f = bt_video_format(v, i);
      if (f->height > 0 || !has(f->mime, "audio")) continue;
      const bool track = audioLanguage.isEmpty() ? f->audio_track <= 1 : audioLanguage == QString::fromUtf8(f->audio_language ? f->audio_language : "");
      if (!track) continue;
      if (!has(f->codecs, "mp4a") && !has(f->codecs, "opus")) continue;
      int& best = has(f->codecs, "mp4a") ? aac : opus;
      if (best < 0 || f->bitrate > bt_video_format(v, best)->bitrate) best = i;
    }
    // The video: per height and frame rate, the best H.264 (into MP4 with AAC) and the best VP9 (into WebM with Opus);
    // AV1 only where neither is offered (the tallest sizes), into MP4 with AAC.
    struct Key { int h, fps; bool operator<(const Key& o) const { return h != o.h ? h > o.h : fps > o.fps; } };
    std::map<Key, std::map<QString, int>> best;
    for (int i = 0; i < bt_video_format_count(v); i++) {
      const bt_format* f = bt_video_format(v, i);
      if (f->height <= 0 || has(f->mime, "audio") || strchr(f->codecs, ',')) continue;   // video alone, not the old joined formats
      const QString c = codecName(f->codecs);
      int& b = best[{f->height, f->fps > 30 ? f->fps : 30}].emplace(c, -1).first->second;
      if (b < 0 || f->bitrate > bt_video_format(v, b)->bitrate) b = i;
    }
    auto add = [&](int vi, int ai, const QString& label) {
      const bt_format* fv = vi >= 0 ? bt_video_format(v, vi) : nullptr;
      const bt_format* fa = ai >= 0 ? bt_video_format(v, ai) : nullptr;
      QStringList what;
      if (fv) what << codecName(fv->codecs);
      if (fa) what << codecName(fa->codecs) + (fv ? QString() : QStringLiteral(" %1 kbps").arg(fa->bitrate / 1000));
      const double size = (fv ? bytes(fv) : 0) + (fa ? bytes(fa) : 0);
      m_choices.push_back({vi, ai});
      m_choiceList << QVariantMap{{"label", label + QStringLiteral(" · ") + QString::fromUtf8(bt_download_ext(fv, fa)).toUpper()},
                                  {"detail", what.join(QStringLiteral(" + ")) + (size > 0 ? QStringLiteral(" · ") + QLocale().formattedDataSize(qint64(size), 0) : QString())}};
    };
    for (auto& [key, byCodec] : best) {
      const bt_format* any = bt_video_format(v, byCodec.begin()->second);
      const QString label = QString::fromUtf8(any->quality && *any->quality ? any->quality : "").section(' ', 0, 0);
      const QString q = label.isEmpty() ? QStringLiteral("%1p").arg(key.h) : label;
      const bool h264 = byCodec.count("H.264"), vp9 = byCodec.count("VP9");
      if (h264) add(byCodec["H.264"], aac >= 0 ? aac : opus, q);
      if (vp9) add(byCodec["VP9"], opus >= 0 ? opus : aac, q);
      if (!h264 && !vp9 && byCodec.count("AV1")) add(byCodec["AV1"], aac >= 0 ? aac : opus, q);
    }
    if (aac >= 0) add(-1, aac, tr("Audio"));
    if (opus >= 0) add(-1, opus, tr("Audio"));
    if (aac >= 0 || opus >= 0) {   // MP3: re-encoded at 192 kbps from the better source (Opus, else AAC)
      const int src = opus >= 0 ? opus : aac;
      m_choices.push_back({-1, src, true});
      m_choiceList << QVariantMap{{"label", tr("Audio") + QStringLiteral(" · MP3")},
                                  {"detail", QStringLiteral("192 kbps · ") + QLocale().formattedDataSize(qint64(192000 * secs / 8), 0)}};
    }
  }
  emit videoChanged();
}

// The title as a file name, with the file type the choice makes.
QString Downloads::fileName(int choice) const {
  if (!m_video || choice < 0 || choice >= (int)m_choices.size()) return {};
  const Choice ch = m_choices[choice];
  const bt_format* fv = ch.video >= 0 ? bt_video_format(m_video.get(), ch.video) : nullptr;
  const bt_format* fa = ch.audio >= 0 ? bt_video_format(m_video.get(), ch.audio) : nullptr;
  QString name = QString::fromUtf8(bt_video_field(m_video.get(), "title"));
  name.replace(QRegularExpression(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]")), QStringLiteral(" "));
  name = name.simplified().left(150);
  while (name.endsWith('.')) name.chop(1);
  if (name.isEmpty()) name = QString::fromUtf8(bt_video_field(m_video.get(), "id"));
  return name + '.' + (ch.mp3 ? QStringLiteral("mp3") : QString::fromUtf8(bt_download_ext(fv, fa)));
}

// Into Downloads\BoxTube; " (2)" and on when the name is taken.
void Downloads::start(int choice) {
  const QString file = fileName(choice);
  if (m_busy || file.isEmpty()) return;
  const QString dir = autoFolder();
  QDir().mkpath(dir);
  const QFileInfo f(file);
  QString path = dir + '/' + file;
  for (int n = 2; QFileInfo::exists(path) || QFileInfo::exists(path + ".v.part") || QFileInfo::exists(path + ".a.part"); n++)
    path = dir + '/' + f.completeBaseName() + QStringLiteral(" (%1).").arg(n) + f.suffix();
  run(choice, path);
}

QUrl Downloads::suggestedFile(int choice) const {
  QString dir = QSettings().value("downloads/lastFolder").toString();
  if (dir.isEmpty() || !QFileInfo(dir).isDir()) dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
  return QUrl::fromLocalFile(dir + '/' + fileName(choice));
}

void Downloads::startTo(int choice, const QUrl& file) {
  const QString path = file.toLocalFile();
  if (m_busy || path.isEmpty() || fileName(choice).isEmpty()) return;
  QSettings().setValue("downloads/lastFolder", QFileInfo(path).absolutePath());
  run(choice, path);
}

void Downloads::run(int choice, const QString& path) {
  const Choice ch = m_choices[choice];
  std::shared_ptr<bt_video> video = m_video;
  const bt_format* fv = ch.video >= 0 ? bt_video_format(video.get(), ch.video) : nullptr;
  const bt_format* fa = ch.audio >= 0 ? bt_video_format(video.get(), ch.audio) : nullptr;
  const QString shown = QFileInfo(path).fileName();

  m_busy = true; m_progress = 0; m_status = tr("Saving %1").arg(shown);
  emit stateChanged();
  auto cancel = std::make_shared<std::atomic<bool>>(false);
  m_cancel = cancel;
  const int ticket = ++m_ticket;
  QPointer<Downloads> self(this);
  const QByteArray target = QDir::toNativeSeparators(path).toUtf8();
  std::thread([self, ticket, video, fv, fa, target, cancel, path, shown] {
    struct Ctx { QPointer<Downloads> self; int ticket; std::shared_ptr<std::atomic<bool>> cancel; } ctx{self, ticket, cancel};
    const int rc = bt_download(MpvItem::core(), video.get(), fv, fa, target.constData(), [](void* u, long long done, long long total) -> int {
      Ctx* c = (Ctx*)u;
      const double p = total > 0 ? double(done) / total : -1;
      QPointer<Downloads> s = c->self; const int t = c->ticket;
      QMetaObject::invokeMethod(qApp, [s, t, p] { if (s && t == s->m_ticket && s->m_busy) { s->m_progress = p; emit s->stateChanged(); } }, Qt::QueuedConnection);
      return *c->cancel ? 1 : 0;
    }, &ctx);
    const QString err = rc ? QString::fromUtf8(bt_download_error()) : QString();
    if (rc) qWarning("download: %s", err.toUtf8().constData());
    QMetaObject::invokeMethod(qApp, [self, ticket, rc, err, path, shown] {
      if (!self || ticket != self->m_ticket) return;
      self->m_busy = false; self->m_progress = rc ? 0 : 1;
      if (!rc) { self->m_file = path; self->m_status = tr("Saved %1").arg(shown); }
      else self->m_status = err == QLatin1String("cancelled") ? tr("Download cancelled") : tr("Download failed: %1").arg(err);
      emit self->stateChanged();
    }, Qt::QueuedConnection);
  }).detach();
}

void Downloads::cancel() { if (m_cancel) *m_cancel = true; }

void Downloads::showFile() {
  if (m_file.isEmpty() || !QFileInfo::exists(m_file)) return;
  // Explorer reads /select,"<path>" only as one argument with the quotes around the path alone: Qt's own quoting of
  // the whole argument makes it open the Documents folder instead.
  QProcess p;
  p.setProgram(QStringLiteral("explorer.exe"));
  p.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(m_file)));
  p.startDetached();
}

void Downloads::copyLink(double atSeconds) {
  if (!m_video) return;
  QString link = QStringLiteral("https://www.youtube.com/watch?v=") + QString::fromUtf8(bt_video_field(m_video.get(), "id"));
  if (atSeconds >= 1) link += QStringLiteral("&t=%1s").arg(qint64(atSeconds));
  QGuiApplication::clipboard()->setText(link);
}
