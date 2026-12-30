// diagnostics.mm, diagnostics_win.cpp, diagnostics_linux.cpp: a log of each run and the stack when the app crashes; on macOS
// also what the video decoder was doing when it froze.
#pragma once
#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

// Everything the app reports goes to <folder>/BoxTube-<date>-<pid>.log as well (the last ten runs are kept).
void diagnosticsStart(const QString& folder);
void diagnosticsEnd();   // the app closes as it should: a log without this line is of a run that did not

// The logs in one zip, to send with a report (qml/SaveLogs.qml): the runs, the crashes and the stacks of a freeze. The
// home folder is written "~" in them, and the video a freeze kept (*.frozen) stays out.
class Logs : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
 public:
  using QObject::QObject;
  Q_INVOKABLE QUrl suggestedFile() const;
  Q_INVOKABLE void save(const QUrl& file);   // in the background; then the file manager shows it
 signals:
  void failed(const QString& why);
};
