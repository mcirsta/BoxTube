// The YouTube account for QML (opt-in): sign-in with a code entered in the person's own browser, the account's
// name and picture, sign-out. Logged out is the default; the core keeps the account in its data directory.
#pragma once
#include <QObject>
#include <QString>
#include <atomic>
#include <memory>
#include <qqmlintegration.h>

class Account : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)
  Q_PROPERTY(QString name READ name NOTIFY changed)
  Q_PROPERTY(QString handle READ handle NOTIFY changed)
  Q_PROPERTY(QString photo READ photo NOTIFY changed)
  // Sign-in in progress: "" none, "starting", "waiting" (code and url shown), "error"
  Q_PROPERTY(QString state READ state NOTIFY changed)
  Q_PROPERTY(QString code READ code NOTIFY changed)
  Q_PROPERTY(QString url READ url NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
 public:
  explicit Account(QObject* parent = nullptr);
  ~Account() override;
  bool signedIn() const { return m_signedIn; }
  QString name() const { return m_name; }
  QString handle() const { return m_handle; }
  QString photo() const { return m_photo; }
  QString state() const { return m_state; }
  QString code() const { return m_code; }
  QString url() const { return m_url; }
  QString error() const { return m_error; }

  Q_INVOKABLE void signIn();    // asks for a code, then waits for the person to approve it
  Q_INVOKABLE void cancel();    // stops waiting
  Q_INVOKABLE void signOut();

 signals:
  void changed();
  void accountChanged();        // signed in or out: pages that depend on the account reload

 private:
  void loadInfo();
  bool m_signedIn = false;
  QString m_name, m_handle, m_photo, m_state, m_code, m_url, m_error;
  std::shared_ptr<std::atomic<bool>> m_cancel;   // the current sign-in's stop flag
};
