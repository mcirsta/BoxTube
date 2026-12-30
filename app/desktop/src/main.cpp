// BoxTube desktop. Usage: boxtube [YouTube link or video id]
#include <thread>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#ifdef Q_OS_LINUX
#include <QApplication>
#endif
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif
#include "diagnostics.h"
#ifdef Q_OS_MACOS
#include "macos.h"
#endif
#ifdef Q_OS_LINUX
#include "symbols_linux.h"
#include <wayland-client.h>
#endif
#include <clocale>
#include "boxtube.h"
#include "videolist.h"

extern bt_core* g_btCore;

static void coreLog(void*, const char* line) { qInfo("core: %s", line); }

// The core reads its scripts from <root>/harness/js and <root>/core/js. Development layout: the executable sits
// somewhere below the source tree; its data then goes to <root>/build/btdata. Installed (packaging/windows): the
// scripts sit beside the executable (macOS: in the bundle's Resources), and the data goes to the user's own folder (%LOCALAPPDATA%\BoxTube,
// ~/Library/Application Support/BoxTube). Linux: bin/boxtube, share/boxtube and ~/.local/share/BoxTube.
static QString findRoot() {
  QDir d(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
  const QDir res(d.absoluteFilePath("../Resources"));
  if (QFileInfo::exists(res.filePath("core/js/session.js"))) return QDir::cleanPath(res.absolutePath());
#elif defined(Q_OS_LINUX)
  const QDir share(d.absoluteFilePath("../share/boxtube"));
  if (QFileInfo::exists(share.filePath("core/js/session.js"))) return QDir::cleanPath(share.absolutePath());
#endif
  for (int i = 0; i < 8; i++) {
    if (QFileInfo::exists(d.filePath("core/js/session.js"))) return d.absolutePath();
    if (!d.cdUp()) break;
  }
  return QString();
}

int main(int argc, char* argv[]) {
  // The pages draw their own controls; the native Windows style would ignore that.
  if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
#ifdef Q_OS_LINUX
  // The player shows the video on a Wayland surface of its own: there is no X11 version.
  if (wl_display* d = wl_display_connect(nullptr)) wl_display_disconnect(d);
  else { fprintf(stderr, "BoxTube needs a Wayland session, and there is none here (X11 is not supported).\n"); return 1; }
  qputenv("QT_QPA_PLATFORM", "wayland");
#endif
#ifdef Q_OS_LINUX
  // The desktop's own file dialogs: Plasma gives them only to a QApplication, GNOME to any; elsewhere they come from the portal.
  // Without, Qt shows a plain one of its own that forgets the suggested name.
  const QByteArray desktop = qgetenv("XDG_CURRENT_DESKTOP");
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME") && !desktop.contains("KDE") && !desktop.contains("GNOME")) qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");
  QApplication app(argc, argv);
#else
  QGuiApplication app(argc, argv);
#endif
#ifdef Q_OS_WIN
  CreateMutexW(nullptr, FALSE, L"BoxTube.running");   // the installer and uninstaller wait while it exists (boxtube.iss)
#endif
  QGuiApplication::setApplicationName("BoxTube");
  QGuiApplication::setDesktopFileName("boxtube");   // Linux: matches boxtube.desktop, so the dock shows its icon
  QIcon icon;   // title bar, taskbar and Alt+Tab; each takes the size it needs
  for (int size : {16, 20, 24, 32, 40, 48, 64, 128, 256}) icon.addFile(QString(":/icons/boxtube-%1.png").arg(size), QSize(size, size));
#ifndef Q_OS_MACOS   // the bundle's icon is the Dock's
  QGuiApplication::setWindowIcon(icon);
#endif
  std::setlocale(LC_NUMERIC, "C");   // numbers in text have a point: for the core

  const QString root = findRoot();
  if (root.isEmpty()) qFatal("cannot find the BoxTube scripts (core/js) above %s", qPrintable(QCoreApplication::applicationDirPath()));
  // Session, account and caches; BOXTUBE_DATA points elsewhere (a second, logged-out profile for testing).
#ifdef Q_OS_MACOS
  const bool installed = root.endsWith("/Contents/Resources");
#elif defined(Q_OS_LINUX)
  const bool installed = root.endsWith("/share/boxtube");
#else
  const bool installed = QDir(root) == QDir(QCoreApplication::applicationDirPath());
#endif
  const QString data = !qEnvironmentVariableIsEmpty("BOXTUBE_DATA") ? qEnvironmentVariable("BOXTUBE_DATA")
                     : installed ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/BoxTube" : root + "/build/btdata";
  QDir().mkpath(data);
#ifdef Q_OS_MACOS
  diagnosticsStart(qEnvironmentVariableIsEmpty("BOXTUBE_DATA") ? QDir::homePath() + "/Library/Logs/BoxTube" : data + "/logs");
#else
  diagnosticsStart(data + "/logs");
#endif
  // Settings kept between runs (appearance, window, player) go to <data>/BoxTube/BoxTube.ini, with the profile.
  QGuiApplication::setOrganizationName("BoxTube");
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data);
  QQuickWindow::setDefaultAlphaBuffer(true);   // the picture lies under what Qt draws (nativesurface.h)
  const QByteArray rootU = QDir::toNativeSeparators(root).toUtf8(), dataU = QDir::toNativeSeparators(data).toUtf8();
  bt_config cfg{};
  cfg.root_dir = rootU.constData(); cfg.data_dir = dataU.constData(); cfg.log = coreLog;
  g_btCore = bt_open(&cfg);
  if (!g_btCore) qFatal("cannot open the BoxTube core");
  bt_preconnect(g_btCore);   // the picture sites, while the first lists load
  std::thread([] { if (bt_prepare_playback(g_btCore)) qWarning("prepare playback: %s", bt_last_error(g_btCore)); }).detach();   // the player version, before any video is chosen

  int rc;
  {
    QQmlApplicationEngine engine;
    engine.addImageProvider("bt", new ThumbnailProvider);
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    engine.addImageProvider("symbol", new SymbolProvider);
#endif
    const QStringList args = app.arguments();
    engine.setInitialProperties({{"initialLink", args.size() > 1 ? args.at(1) : QString()}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("BoxTube", "Main");
    rc = app.exec();
  }   // the pages and players end here, and with them their media streams, while the core is still there
  // The core is not closed: threads that cannot be waited for (a list loading, the last viewing report) may still
  // be in it, and it holds nothing to save. Closing it first, with the players still fetching, crashed on exit.
  diagnosticsEnd();
  return rc;
}
