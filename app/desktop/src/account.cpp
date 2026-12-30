#include "account.h"
#include "playeritem.h"
#include "boxtube.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QPointer>
#include <QTimer>
#include <QWindow>
#include <chrono>
#include <functional>
#include <thread>

static QString u8(const char* s) { return QString::fromUtf8(s ? s : ""); }

Account::Account(QObject* parent) : QObject(parent) {
  m_signedIn = bt_signed_in(PlayerItem::core()) != 0;
  m_webSignedIn = bt_web_signed_in(PlayerItem::core()) != 0;
  if (m_signedIn || m_webSignedIn) loadInfo();
}

Account::~Account() { if (m_cancel) *m_cancel = true; }

// BoxTube in front again, after the browser's window (macOS and Linux leave another program there; a Wayland compositor may only mark BoxTube as wanting attention).
static void toFront() {
#ifndef Q_OS_WIN
  for (QWindow* w : QGuiApplication::topLevelWindows()) {
    if (w->type() != Qt::Window || !w->isVisible()) continue;
    if (w->windowStates() & Qt::WindowMinimized) w->setWindowStates(w->windowStates() & ~Qt::WindowMinimized);
    w->raise(); w->requestActivate();
  }
#endif
}

void Account::loadInfo() {
  QPointer<Account> self(this);
  std::thread([self] {
    const char *name = "", *handle = "", *photo = "";
    const int rc = bt_account_info(PlayerItem::core(), &name, &handle, &photo);
    const QString n = rc ? QString() : u8(name), h = rc ? QString() : u8(handle), p = rc ? QString() : u8(photo);
    const bool ch = rc || bt_account_has_channel(PlayerItem::core()) != 0;   // unknown: let YouTube decide
    if (rc) qWarning("account: %s", bt_last_error(PlayerItem::core()));
    QVariantList channels;   // the side menu's channels, with a web sign-in
    char* text = nullptr;
    if (bt_web_signed_in(PlayerItem::core())) {
      if (bt_subscribed_channels(PlayerItem::core(), &text)) qWarning("account: channels: %s", bt_last_error(PlayerItem::core()));
      for (const QString& line : u8(text).split('\n', Qt::SkipEmptyParts)) {
        const QStringList f = line.split('\t');
        if (f.size() >= 4) channels << QVariantMap{{"id", f[0]}, {"name", f[1]}, {"photo", f[2]}, {"fresh", f[3] == QLatin1String("1")}};
      }
      bt_free(text);
    }
    QMetaObject::invokeMethod(qApp, [self, n, h, p, ch, channels] {
      if (!self) return;
      self->m_name = n; self->m_handle = h; self->m_photo = p; self->m_hasChannel = ch; self->m_channels = channels;
      emit self->changed();
    }, Qt::QueuedConnection);
  }).detach();
}

void Account::watch(const QString& videoId) {
  const int ticket = ++m_ticket;
  m_videoId = videoId; m_like = 0; m_subscribed = false; m_playlists.clear(); m_videoKnown = false; m_actionError.clear();
  emit videoChanged();
  if (!(m_signedIn || m_webSignedIn) || videoId.isEmpty()) return;
  QPointer<Account> self(this);
  const QByteArray id = videoId.toUtf8();
  const bool tv = m_signedIn;   // the playlists to save to come only with the TV sign-in
  std::thread([self, ticket, id, tv] {
    int like = 0, sub = 0;
    char* text = nullptr;
    const int rc = bt_video_account(PlayerItem::core(), id.constData(), &like, &sub);
    if (rc) qWarning("account: %s", bt_last_error(PlayerItem::core()));
    else if (tv && bt_video_playlists(PlayerItem::core(), id.constData(), &text)) qWarning("account: playlists: %s", bt_last_error(PlayerItem::core()));
    QVariantList lists;
    for (const QString& line : u8(text).split('\n', Qt::SkipEmptyParts)) {
      const QStringList f = line.split('\t');
      if (f.size() >= 3) lists << QVariantMap{{"id", f[0]}, {"title", f[1]}, {"contains", f[2] == QLatin1String("1")}, {"privacy", f.value(3)}};
    }
    bt_free(text);
    QMetaObject::invokeMethod(qApp, [self, ticket, rc, like, sub, lists] {
      if (!self || ticket != self->m_ticket || rc) return;
      self->m_like = like; self->m_subscribed = sub != 0; self->m_playlists = lists; self->m_videoKnown = true;
      emit self->videoChanged();
    }, Qt::QueuedConnection);
  }).detach();
}

// Shown at once; put back (with the reason) if YouTube refuses it.
void Account::act(const QByteArray& action, const QByteArray& id, const QByteArray& extra, std::function<void(Account*)> undo,
                  std::function<void(Account*, const QString&)> done) {
  m_actionError.clear();
  emit videoChanged();
  QPointer<Account> self(this);
  std::thread([self, action, id, extra, undo, done] {
    char* result = nullptr;
    const int rc = bt_account_act(PlayerItem::core(), action.constData(), id.constData(), extra.isEmpty() ? nullptr : extra.constData(), &result);
    const QString answer = u8(result);
    bt_free(result);
    if (!rc) {
      if (done) QMetaObject::invokeMethod(qApp, [self, done, answer] { if (self) { done(self.data(), answer); emit self->videoChanged(); } }, Qt::QueuedConnection);
      return;
    }
    const QString err = u8(bt_last_error(PlayerItem::core()));
    qWarning("account: %s %s: %s", action.constData(), id.constData(), err.toUtf8().constData());
    QMetaObject::invokeMethod(qApp, [self, undo, err] {
      if (!self) return;
      undo(self.data());
      self->m_actionError = err;
      emit self->videoChanged();
    }, Qt::QueuedConnection);
  }).detach();
}

void Account::setLike(int like) {
  if (!(m_signedIn || m_webSignedIn) || m_videoId.isEmpty() || like == m_like) return;
  const int was = m_like; const QString vid = m_videoId;
  m_like = like;
  act(like > 0 ? "like" : like < 0 ? "dislike" : "removelike", vid.toUtf8(), {}, [was, vid](Account* a) { if (a->m_videoId == vid) a->m_like = was; });
}

void Account::setSubscribed(bool on, const QString& channelId) {
  if (!(m_signedIn || m_webSignedIn) || channelId.isEmpty() || on == m_subscribed) return;
  const QString vid = m_videoId;
  m_subscribed = on;
  act(on ? "subscribe" : "unsubscribe", channelId.toUtf8(), {}, [on, vid](Account* a) { if (a->m_videoId == vid) a->m_subscribed = !on; });
}

void Account::setContains(const QString& vid, const QString& playlistId, bool on) {
  if (m_videoId != vid) return;
  for (QVariant& p : m_playlists) {
    QVariantMap m = p.toMap();
    if (m.value("id").toString() == playlistId) { m["contains"] = on; p = m; }
  }
}

void Account::setInPlaylist(const QString& playlistId, bool on) {
  if (!m_signedIn || m_videoId.isEmpty() || playlistId.isEmpty()) return;
  const QString vid = m_videoId;
  setContains(vid, playlistId, on);
  act(on ? "playlist_add" : "playlist_remove", vid.toUtf8(), playlistId.toUtf8(), [vid, playlistId, on](Account* a) { a->setContains(vid, playlistId, !on); });
}

void Account::createPlaylist(const QString& title) {
  const QString t = title.trimmed();
  if (!m_signedIn || m_videoId.isEmpty() || t.isEmpty()) return;
  const QString vid = m_videoId;
  act("playlist_create", t.toUtf8(), vid.toUtf8(), [](Account*) {}, [vid, t](Account* a, const QString& id) {
    if (a->m_videoId == vid && !id.isEmpty()) a->m_playlists << QVariantMap{{"id", id}, {"title", t}, {"contains", true}, {"privacy", "PRIVATE"}};
  });
}

// Not on Windows, which always encrypts: a sign-in kept in a plain file is asked about (not one that follows another into the keychain or keyring).
QString Account::stateAfterSignIn() const {
#ifndef Q_OS_WIN
  if (bt_signin_storage(PlayerItem::core()) == 1) return QStringLiteral("storage");
#endif
  return {};
}

void Account::chooseStorage(bool keychain) {
  if (m_state != QLatin1String("storage")) return;
  QPointer<Account> self(this);
  std::thread([self, keychain] {   // the system may ask the person meanwhile
    const QString err = bt_set_signin_storage(PlayerItem::core(), keychain) ? u8(bt_last_error(PlayerItem::core())) : QString();
    QMetaObject::invokeMethod(qApp, [self, err] {
      if (!self || self->m_state != QLatin1String("storage")) return;
      self->m_error = err;
      if (err.isEmpty()) self->m_state.clear();
      emit self->changed();
    }, Qt::QueuedConnection);
  }).detach();
}

void Account::signIn() {
  if (m_state == QLatin1String("starting") || m_state == QLatin1String("waiting")) return;
  if (m_cancel) *m_cancel = true;
  auto stop = std::make_shared<std::atomic<bool>>(false);
  m_cancel = stop;
  m_state = QStringLiteral("starting"); m_code.clear(); m_url.clear(); m_error.clear();
  emit changed();
  QPointer<Account> self(this);
  auto post = [self, stop](std::function<void(Account*)> f) {
    QMetaObject::invokeMethod(qApp, [self, stop, f] { if (self && !*stop) f(self.data()); }, Qt::QueuedConnection);
  };
  std::thread([stop, post] {
    bt_core* core = PlayerItem::core();
    bt_signin* s = nullptr;
    if (bt_signin_start(core, &s)) {
      const QString err = u8(bt_last_error(core));
      post([err](Account* a) { a->m_state = QStringLiteral("error"); a->m_error = err; emit a->changed(); });
      return;
    }
    const QString code = u8(bt_signin_code(s)), url = u8(bt_signin_url(s));
    post([code, url](Account* a) { a->m_state = QStringLiteral("waiting"); a->m_code = code; a->m_url = url; emit a->changed(); });
    int rc = 2;
    while (!*stop && rc == 2) {
      for (int i = 0; i < bt_signin_interval(s) * 10 && !*stop; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
      if (!*stop) rc = bt_signin_poll(core, s);
    }
    const QString err = rc == 1 ? u8(bt_last_error(core)) : QString();
    bt_signin_free(s);
    if (*stop) return;
    if (rc == 0) post([](Account* a) {
      a->m_state = a->stateAfterSignIn(); a->m_code.clear(); a->m_url.clear(); a->m_signedIn = true;
      emit a->changed(); emit a->accountChanged();
      a->loadInfo();
    });
    else post([err](Account* a) { a->m_state = QStringLiteral("error"); a->m_error = err; emit a->changed(); });
  }).detach();
}

void Account::signInWeb() {
  if (m_state == QLatin1String("browser") || m_state == QLatin1String("reading")) return;
  if (m_cancel) *m_cancel = true;
  m_cancel.reset();
  m_state = QStringLiteral("browser"); m_code.clear(); m_url.clear(); m_error.clear();
  emit changed();
  const int run = ++m_webRun;
#ifndef Q_OS_WIN
  auto* look = new QTimer(this);   // for the moment the window is closed
  connect(look, &QTimer::timeout, this, [this, look, run] {
    if (run != m_webRun || m_state != QLatin1String("browser")) { look->deleteLater(); return; }
    if (!bt_web_signin_reading(PlayerItem::core())) return;
    look->deleteLater();
    m_state = QStringLiteral("reading");
    emit changed();
    toFront();
  });
  look->start(150);
#endif
  QPointer<Account> self(this);
  std::thread([self, run] {
    const int rc = bt_web_signin(PlayerItem::core());
    const QString err = rc ? u8(bt_last_error(PlayerItem::core())) : QString();
    QMetaObject::invokeMethod(qApp, [self, run, rc, err] {
      if (!self) return;
      const bool waiting = run == self->m_webRun && (self->m_state == QLatin1String("browser") || self->m_state == QLatin1String("reading"));   // not cancelled meanwhile
      if (waiting) toFront();
      if (rc == 0) {
        self->m_webSignedIn = true;
        if (waiting || self->m_state.isEmpty()) self->m_state = self->stateAfterSignIn();   // also with the panel closed meanwhile
        emit self->changed(); emit self->accountChanged();
        self->loadInfo();   // the name and picture (from the web client if there is no code sign-in), the channels
      } else if (waiting) { self->m_state = QStringLiteral("error"); self->m_error = err; emit self->changed(); }
    }, Qt::QueuedConnection);
  }).detach();
}

void Account::finishWeb() { if (m_state == QLatin1String("browser")) bt_web_signin_end(PlayerItem::core(), 1); }

void Account::cancel() {
  if (m_state == QLatin1String("browser") || m_state == QLatin1String("reading")) bt_web_signin_end(PlayerItem::core(), 0);
  if (m_cancel) *m_cancel = true;
  m_cancel.reset();
  m_state.clear(); m_code.clear(); m_url.clear(); m_error.clear();
  emit changed();
}

void Account::allowCookies() {
  QPointer<Account> self(this);
  std::thread([self] {
    const int rc = bt_web_allow_cookies(PlayerItem::core());
    const QString err = rc ? u8(bt_last_error(PlayerItem::core())) : QString();
    if (rc) qWarning("account: cookies: %s", qPrintable(err));
    QMetaObject::invokeMethod(qApp, [self, err] {
      if (!self) return;
      if (!err.isEmpty()) { emit self->cookiesRefused(err); return; }
      self->loadInfo();   // the channels too
      emit self->accountChanged();
    }, Qt::QueuedConnection);
  }).detach();
}

void Account::signOut() {
  cancel();
  QPointer<Account> self(this);
  std::thread([self] {
    int rc = bt_signout(PlayerItem::core());
    QString err = rc ? u8(bt_last_error(PlayerItem::core())) : QString();
    if (bt_web_signout(PlayerItem::core())) { rc = 1; err = u8(bt_last_error(PlayerItem::core())); }
    QMetaObject::invokeMethod(qApp, [self, err] {
      if (!self) return;
      self->m_signedIn = bt_signed_in(PlayerItem::core()) != 0;
      self->m_webSignedIn = bt_web_signed_in(PlayerItem::core()) != 0;
      self->m_name.clear(); self->m_handle.clear(); self->m_photo.clear(); self->m_channels.clear(); self->m_error = err;
      emit self->changed(); emit self->accountChanged();
    }, Qt::QueuedConnection);
  }).detach();
}
