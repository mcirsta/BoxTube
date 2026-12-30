#include "showfile_linux.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QFileInfo>
#include <QUrl>

// The file manager shows a file in its folder when asked over D-Bus; without one that can, the folder is opened.
void showInFolder(const QString& path) {
  if (QFileInfo(path).isDir()) { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); return; }
  QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"), QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
  ask << QStringList{QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)} << QString();
  auto* answer = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(ask), qApp);
  QObject::connect(answer, &QDBusPendingCallWatcher::finished, qApp, [path](QDBusPendingCallWatcher* w) {
    if (w->isError()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    w->deleteLater();
  });
}
