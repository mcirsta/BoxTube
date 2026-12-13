// Share and download for the video playing: its link for the clipboard, and saving it in a chosen quality and file
// type (bt_download joins the video and audio without re-encoding). Where to: asked each time (the menu's file dialog,
// suggestedFile then startTo), or with autoSave straight into Downloads\BoxTube (start). One download at a time.
#pragma once
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <memory>
#include "boxtube.h"
#include "videolist.h"

class Downloads : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  // What the playing video can be saved as: {label: "1080p60 · MP4", detail: "H.264 + AAC · 412 MB"}, tallest first,
  // then the audio alone (as YouTube sends it, and as MP3). Empty for a live broadcast.
  Q_PROPERTY(QVariantList choices READ choices NOTIFY videoChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(double progress READ progress NOTIFY stateChanged)   // 0..1; -1 when the size is unknown
  Q_PROPERTY(QString status READ status NOTIFY stateChanged)      // "Saving <name>", "Saved <name>", the error
  Q_PROPERTY(QString file READ file NOTIFY stateChanged)          // the last file saved
  Q_PROPERTY(bool autoSave READ autoSave WRITE setAutoSave NOTIFY settingsChanged)   // kept between runs
  Q_PROPERTY(QString autoFolder READ autoFolder CONSTANT)         // where autoSave saves: Downloads\BoxTube
 public:
  explicit Downloads(QObject* parent = nullptr);
  ~Downloads() override;
  static Downloads* instance() { return s_instance; }
  // The player's video (shared with it), and the language of the audio it plays (the download takes the same track).
  void setVideo(std::shared_ptr<bt_video> video, const QString& audioLanguage, bool live);

  QVariantList choices() const { return m_choiceList; }
  bool busy() const { return m_busy; }
  double progress() const { return m_progress; }
  QString status() const { return m_status; }
  QString file() const { return m_file; }
  bool autoSave() const { return m_autoSave; }
  void setAutoSave(bool on);
  QString autoFolder() const;
  Q_INVOKABLE void start(int choice);                                  // into autoFolder
  Q_INVOKABLE QUrl suggestedFile(int choice) const;                    // for the file dialog: the last folder, the title
  Q_INVOKABLE void startTo(int choice, const QUrl& file);              // where the file dialog says
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void showFile();                       // the saved file in its folder (Explorer)
  Q_INVOKABLE void copyLink(double atSeconds = -1);  // the video's address; atSeconds >= 0: starting there
  // A whole list (a playlist): every video, one after another, into a folder named after it inside folder (empty:
  // autoFolder). kind: 0 MP4 (H.264 + AAC), 1 the best quality (MKV, or MP4 when that is H.264), 2 M4A, 3 Opus, 4 MP3.
  // Pages not loaded yet are loaded first; files already there are skipped.
  Q_INVOKABLE QVariantList listChoices() const;
  Q_INVOKABLE void startList(VideoList* list, const QString& title, int kind, const QUrl& folder = QUrl());

 signals:
  void videoChanged();
  void stateChanged();
  void settingsChanged();

 private:
  struct Choice { int video = -1, audio = -1; bool mp3 = false; };
  static Downloads* s_instance;
  std::shared_ptr<bt_video> m_video;
  std::vector<Choice> m_choices;
  QVariantList m_choiceList;
  bool m_busy = false;
  double m_progress = 0;
  QString m_status, m_file;
  std::shared_ptr<std::atomic<bool>> m_cancel;
  int m_ticket = 0;
  bool m_autoSave = false;
  QString fileName(int choice) const;   // "<title>.<ext>"
  void run(int choice, const QString& path);
  void runList(const QStringList& ids, const QString& dir, int kind);
};
