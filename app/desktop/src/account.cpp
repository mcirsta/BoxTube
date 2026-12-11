#include "account.h"
#include "mpvitem.h"
#include "boxtube.h"
#include <QCoreApplication>
#include <QPointer>
#include <chrono>
#include <functional>
#include <thread>

static QString u8(const char* s) { return QString::fromUtf8(s ? s : ""); }

Account::Account(QObject* parent) : QObject(parent) {
  m_signedIn = bt_signed_in(MpvItem::core()) != 0;
  if (m_signedIn) loadInfo();
}

Account::~Account() { if (m_cancel) *m_cancel = true; }

void Account::loadInfo() {
  QPointer<Account> self(this);
  std::thread([self] {
    const char *name = "", *handle = "", *photo = "";
    const int rc = bt_account_info(MpvItem::core(), &name, &handle, &photo);
    const QString n = rc ? QString() : u8(name), h = rc ? QString() : u8(handle), p = rc ? QString() : u8(photo);
    if (rc) qWarning("account: %s", bt_last_error(MpvItem::core()));
    QMetaObject::invokeMethod(qApp, [self, n, h, p] {
      if (!self) return;
      self->m_name = n; self->m_handle = h; self->m_photo = p;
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
    bt_core* core = MpvItem::core();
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
      a->m_state.clear(); a->m_code.clear(); a->m_url.clear(); a->m_signedIn = true;
      emit a->changed(); emit a->accountChanged();
      a->loadInfo();
    });
    else post([err](Account* a) { a->m_state = QStringLiteral("error"); a->m_error = err; emit a->changed(); });
  }).detach();
}

void Account::cancel() {
  if (m_cancel) *m_cancel = true;
  m_cancel.reset();
  m_state.clear(); m_code.clear(); m_url.clear(); m_error.clear();
  emit changed();
}

void Account::signOut() {
  cancel();
  QPointer<Account> self(this);
  std::thread([self] {
    const int rc = bt_signout(MpvItem::core());
    const QString err = rc ? u8(bt_last_error(MpvItem::core())) : QString();
    QMetaObject::invokeMethod(qApp, [self, err] {
      if (!self) return;
      self->m_signedIn = bt_signed_in(MpvItem::core()) != 0;
      self->m_name.clear(); self->m_handle.clear(); self->m_photo.clear(); self->m_error = err;
      emit self->changed(); emit self->accountChanged();
    }, Qt::QueuedConnection);
  }).detach();
}
