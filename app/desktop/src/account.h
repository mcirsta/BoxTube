// The YouTube account for QML (opt-in), two ways, held side by side: a code entered in the person's own browser (the
// TV app's sign-in: likes, subscriptions, history, playlists, the account's name and picture), and the web sign-in in
// the person's own Chrome or Edge (youtube.com's own home with its topic chips). Sign-out ends both. Logged out is the default; the core keeps the account in its data directory.
#pragma once
#include <QObject>
#include <QString>
#include <QVariant>
#include <atomic>
#include <functional>
#include <memory>
#include <qqmlintegration.h>

class Account : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)          // with a code (the TV token)
  Q_PROPERTY(bool webSignedIn READ webSignedIn NOTIFY changed)    // in the browser (youtube.com's cookies)
  Q_PROPERTY(QString name READ name NOTIFY changed)
  Q_PROPERTY(QString handle READ handle NOTIFY changed)
  Q_PROPERTY(QString photo READ photo NOTIFY changed)
  Q_PROPERTY(QVariantList channels READ channels NOTIFY changed)   // followed channels (web sign-in): {id, name, photo, fresh}
  Q_PROPERTY(bool hasChannel READ hasChannel NOTIFY changed)   // without a YouTube channel no playlists can be created
  // Sign-in in progress: "" none, "starting", "waiting" (code and url shown), "browser" (the browser window is open),
  // "reading" (macOS: it is closed, its session is being read),
  // "error"; on macOS after it, "storage": how the sign-in is to be kept (chooseStorage; until then, and if the
  // person closes the question, in a private file)
  Q_PROPERTY(QString state READ state NOTIFY changed)
  Q_PROPERTY(QString code READ code NOTIFY changed)
  Q_PROPERTY(QString url READ url NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  // The account's relation to the video on the watch page (watch()): like 1, dislike -1, neither 0; subscribed to its
  // channel; the playlists it can be saved to (Watch later and the account's own: {id, title, contains, privacy}),
  // saved: in at least one of them. actionError: why the last change was refused ("" none).
  Q_PROPERTY(QString videoId READ videoId NOTIFY videoChanged)
  Q_PROPERTY(int like READ like NOTIFY videoChanged)
  Q_PROPERTY(bool subscribed READ subscribed NOTIFY videoChanged)
  Q_PROPERTY(QVariantList playlists READ playlists NOTIFY videoChanged)
  Q_PROPERTY(bool saved READ saved NOTIFY videoChanged)
  Q_PROPERTY(bool videoKnown READ videoKnown NOTIFY videoChanged)
  Q_PROPERTY(QString actionError READ actionError NOTIFY videoChanged)
 public:
  explicit Account(QObject* parent = nullptr);
  ~Account() override;
  bool signedIn() const { return m_signedIn; }
  bool webSignedIn() const { return m_webSignedIn; }
  QString name() const { return m_name; }
  QString handle() const { return m_handle; }
  QString photo() const { return m_photo; }
  bool hasChannel() const { return m_hasChannel; }
  QVariantList channels() const { return m_channels; }
  QString state() const { return m_state; }
  QString code() const { return m_code; }
  QString url() const { return m_url; }
  QString error() const { return m_error; }
  QString videoId() const { return m_videoId; }
  int like() const { return m_like; }
  bool subscribed() const { return m_subscribed; }
  QVariantList playlists() const { return m_playlists; }
  bool saved() const { for (const QVariant& p : m_playlists) if (p.toMap().value("contains").toBool()) return true; return false; }
  bool videoKnown() const { return m_videoKnown; }
  QString actionError() const { return m_actionError; }

  Q_INVOKABLE void signIn();    // asks for a code, then waits for the person to approve it
  Q_INVOKABLE void signInWeb(); // opens the browser on Google's sign-in page; done when the person closes it, on macOS also by itself
  Q_INVOKABLE void finishWeb(); // macOS: the person says they are signed in there: closes the window and goes on
  Q_INVOKABLE void cancel();    // stops waiting (an open browser window still finishes the web sign-in; on macOS it is closed)
  Q_INVOKABLE void chooseStorage(bool keychain);   // answers "storage"; if it fails, error says why and it is asked still
  Q_INVOKABLE void signOut();
  Q_INVOKABLE void allowCookies();   // the person accepts YouTube's cookies, for their web sign-in here; the pages load again
  Q_INVOKABLE void watch(const QString& videoId);   // reads the like and subscription for the watch page's video
  Q_INVOKABLE void setLike(int like);               // 1 like, -1 dislike, 0 neither (the current video)
  Q_INVOKABLE void setSubscribed(bool on, const QString& channelId);
  Q_INVOKABLE void setInPlaylist(const QString& playlistId, bool on);   // the current video in that playlist or not
  Q_INVOKABLE void createPlaylist(const QString& title);              // a new private playlist holding the current video

 signals:
  void changed();
  void cookiesRefused(const QString& why);   // allowCookies() did not work
  void accountChanged();        // signed in or out: pages that depend on the account reload
  void videoChanged();

 private:
  void loadInfo();
  QString stateAfterSignIn() const;
  void act(const QByteArray& action, const QByteArray& id, const QByteArray& extra, std::function<void(Account*)> undo,
           std::function<void(Account*, const QString&)> done = nullptr);
  void setContains(const QString& vid, const QString& playlistId, bool on);
  QString m_videoId, m_actionError;
  int m_like = 0, m_ticket = 0;
  bool m_subscribed = false, m_videoKnown = false;
  QVariantList m_playlists, m_channels;
  bool m_signedIn = false, m_webSignedIn = false, m_hasChannel = true;
  QString m_name, m_handle, m_photo, m_state, m_code, m_url, m_error;
  int m_webRun = 0;   // counts the web sign-ins, so that a cancelled one's end is not taken for the next one's
  std::shared_ptr<std::atomic<bool>> m_cancel;   // the current sign-in's stop flag
};
