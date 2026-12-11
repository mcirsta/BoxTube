#include "videolist.h"
#include "mpvitem.h"
#include <QCoreApplication>
#include <QImage>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>
#include <QUrl>
#include <thread>

static QString u8(const char* s) { return QString::fromUtf8(s ? s : ""); }

QVariant VideoList::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() >= m_items.size()) return {};
  const Video& v = m_items.at(index.row());
  switch (role) {
    case IdRole: return v.id;
    case TitleRole: return v.title;
    case ChannelRole: return v.channel;
    case ChannelIdRole: return v.channelId;
    case AvatarRole: return v.avatar;
    case DurationRole: return v.duration;
    case ViewsRole: return v.views;
    case PublishedRole: return v.published;
    case ThumbnailRole: return v.thumbnail;
    case SnippetRole: return v.snippet;
    case LiveRole: return v.live;
    case ShelfRole: return v.shelf;
    default: return {};
  }
}

QHash<int, QByteArray> VideoList::roleNames() const {
  return {{IdRole, "videoId"}, {TitleRole, "title"}, {ChannelRole, "channel"}, {ChannelIdRole, "channelId"}, {AvatarRole, "avatar"},
          {DurationRole, "duration"}, {ViewsRole, "views"}, {PublishedRole, "published"}, {ThumbnailRole, "thumbnail"},
          {SnippetRole, "snippet"}, {LiveRole, "live"}, {ShelfRole, "shelf"}};
}

void VideoList::home() { start(0, QString()); }
void VideoList::search(const QString& query) { const QString q = query.trimmed(); if (!q.isEmpty()) start(1, q); }
void VideoList::openChip(int index) {
  if (!m_chipList || index < 0 || index >= m_chips.size()) return;
  m_selectedChip = index;
  start(3, QString(), index);
}

void VideoList::loadMore() { if (!m_busy && hasMore()) start(2, QString()); }

void VideoList::clear() {
  ++m_ticket;
  beginResetModel(); m_items.clear(); endResetModel();
  m_owner.reset(); m_last = nullptr; m_busy = false; m_error.clear(); m_message.clear();
  m_chipOwner.reset(); m_chipList = nullptr; m_chips.clear(); m_selectedChip = -1;
  m_shelves.clear(); m_shelfKinds.clear();
  emit changed();
}

void VideoList::reset(std::shared_ptr<void> owner, const bt_list* first, const QString& error) {
  ++m_ticket;
  m_busy = false;
  take(std::move(owner), first, false, error);
}

void VideoList::start(int kind, const QString& query, int chip) {
  const int ticket = ++m_ticket;
  if (kind != 2) { beginResetModel(); m_items.clear(); endResetModel(); m_owner.reset(); m_last = nullptr; m_message.clear(); }
  m_busy = true; m_error.clear();
  emit changed();
  QPointer<VideoList> self(this);
  const QByteArray q = query.toUtf8();
  const std::shared_ptr<void> keep = m_owner;   // the page "more" continues from stays alive while it runs
  const bool fromChips = kind == 3;
  const std::shared_ptr<void> keepChips = m_chipOwner;
  const bt_list* from = fromChips ? m_chipList : m_last;
  std::thread([self, ticket, kind, q, keep, keepChips, from, chip] {
    bt_list* l = nullptr;
    const int rc = kind == 0 ? bt_home(MpvItem::core(), &l) : kind == 1 ? bt_search(MpvItem::core(), q.constData(), &l)
                 : kind == 3 ? bt_list_chip_open(MpvItem::core(), from, chip, &l) : bt_list_more(MpvItem::core(), from, &l);
    const QString err = rc ? u8(bt_last_error(MpvItem::core())) : QString();
    std::shared_ptr<void> owner(l, [](void* p) { bt_list_free((bt_list*)p); });
    QMetaObject::invokeMethod(qApp, [self, ticket, kind, owner, l, err] {
      if (!self || ticket != self->m_ticket) return;   // gone, or a newer request
      self->m_busy = false;
      self->take(owner, l, kind == 2, err);
    }, Qt::QueuedConnection);
  }).detach();
}

void VideoList::take(std::shared_ptr<void> owner, const bt_list* l, bool append, const QString& error) {
  QVector<Video> add;
  for (int i = 0; i < bt_list_count(l); i++) {
    const bt_item* it = bt_list_item(l, i);
    add.push_back({u8(it->id), u8(it->title), u8(it->channel), u8(it->channel_id), u8(it->channel_avatar), u8(it->duration), u8(it->views),
                   u8(it->published), u8(it->thumbnail), u8(it->snippet), it->length_seconds, it->live, it->shelf});
  }
  if (append) {
    if (!add.isEmpty()) { beginInsertRows({}, m_items.size(), m_items.size() + add.size() - 1); m_items += add; endInsertRows(); }
  } else {
    beginResetModel(); m_items = add; endResetModel();
    m_message = u8(bt_list_message(l));
    m_shelves.clear(); m_shelfKinds.clear();
    for (int i = 0; i < bt_list_shelf_count(l); i++) { const char* k = ""; m_shelves << u8(bt_list_shelf(l, i, &k)); m_shelfKinds << u8(k); }
  }
  if (bt_list_chip_count(l) > 0) {   // a page with its own chips (the home page): these are the ones shown
    m_chips.clear(); m_selectedChip = -1;
    for (int i = 0; i < bt_list_chip_count(l); i++) { int sel = 0; m_chips << u8(bt_list_chip(l, i, &sel)); if (sel) m_selectedChip = i; }
    m_chipOwner = owner; m_chipList = l;
  }
  if (l || !append) { m_owner = std::move(owner); m_last = l; }   // a failed "more" keeps the page it came from
  m_error = error;
  emit changed();
}

void WatchPage::load(const QString& videoId) {
  if (videoId.isEmpty()) return;
  const int ticket = ++m_ticket;
  m_id = videoId; m_page.reset(); m_error.clear(); m_busy = true;
  m_related->clear();
  emit changed();
  QPointer<WatchPage> self(this);
  const QByteArray id = videoId.toUtf8();
  std::thread([self, ticket, id] {
    bt_page* p = nullptr;
    const int rc = bt_watch(MpvItem::core(), id.constData(), &p);
    const QString err = rc ? u8(bt_last_error(MpvItem::core())) : QString();
    std::shared_ptr<bt_page> page(p, bt_page_free);
    QMetaObject::invokeMethod(qApp, [self, ticket, page, err] {
      if (!self || ticket != self->m_ticket) return;
      self->m_page = page; self->m_error = err; self->m_busy = false;
      self->m_related->reset(page, page ? bt_page_related(page.get()) : nullptr, err);
      emit self->changed();
    }, Qt::QueuedConnection);
  }).detach();
}

void ChannelPage::load(const QString& channelId) { if (!channelId.isEmpty()) start(channelId, -1); }
void ChannelPage::openTab(int index) { if (m_page && index >= 0 && index < m_tabs.size() && !m_busy) start(m_id, index); }

void ChannelPage::start(const QString& id, int tab) {
  const int ticket = ++m_ticket;
  const std::shared_ptr<bt_page> from = tab >= 0 ? m_page : nullptr;
  if (tab < 0) { m_page.reset(); m_tabs.clear(); m_selectedTab = -1; }
  else m_selectedTab = tab;
  m_id = id; m_error.clear(); m_busy = true;
  m_videos->clear();
  emit changed();
  QPointer<ChannelPage> self(this);
  const QByteArray idUtf8 = id.toUtf8();
  std::thread([self, ticket, idUtf8, from, tab] {
    bt_page* p = nullptr;
    const int rc = from ? bt_channel_tab(MpvItem::core(), from.get(), tab, &p) : bt_channel(MpvItem::core(), idUtf8.constData(), &p);
    const QString err = rc ? u8(bt_last_error(MpvItem::core())) : QString();
    std::shared_ptr<bt_page> page(p, bt_page_free);
    QMetaObject::invokeMethod(qApp, [self, ticket, page, err] {
      if (!self || ticket != self->m_ticket) return;
      self->m_busy = false; self->m_error = err;
      if (page) {
        self->m_page = page; self->m_tabs.clear();
        for (int i = 0; i < bt_page_tab_count(page.get()); i++) { int sel = 0; self->m_tabs << u8(bt_page_tab(page.get(), i, &sel)); if (sel) self->m_selectedTab = i; }
      }
      self->m_videos->reset(page, page ? bt_page_list(page.get()) : nullptr, err);
      emit self->changed();
    }, Qt::QueuedConnection);
  }).detach();
}

void ChannelPage::clear() {
  ++m_ticket;
  m_id.clear(); m_page.reset(); m_tabs.clear(); m_selectedTab = -1; m_error.clear(); m_busy = false;
  m_videos->clear();
  emit changed();
}

void WatchPage::clear() {
  ++m_ticket;
  m_id.clear(); m_page.reset(); m_error.clear(); m_busy = false;
  m_related->clear();
  emit changed();
}

namespace {
class ThumbnailResponse : public QQuickImageResponse, public QRunnable {
 public:
  ThumbnailResponse(QString url, QSize size) : m_url(std::move(url)), m_size(size) { setAutoDelete(false); }
  QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
  QString errorString() const override { return m_error; }
  void run() override {
    unsigned char* data = nullptr; size_t size = 0;
    const QByteArray url = m_url.toUtf8();
    if (bt_image(MpvItem::core(), url.constData(), &data, &size)) m_error = u8(bt_last_error(MpvItem::core()));
    else {
      m_image = QImage::fromData(data, int(size));
      if (m_image.isNull()) m_error = QStringLiteral("picture could not be decoded");
      else if (m_size.isValid() && m_size.width() > 0 && m_size.width() < m_image.width())
        m_image = m_image.scaledToWidth(m_size.width(), Qt::SmoothTransformation);
    }
    bt_free(data);
    emit finished();
  }
 private:
  QString m_url, m_error;
  QSize m_size;
  QImage m_image;
};

QThreadPool* thumbnailPool() {   // a few downloads at a time; each thread keeps its own connection
  static QThreadPool* pool = [] { auto* p = new QThreadPool; p->setMaxThreadCount(6); return p; }();
  return pool;
}
}  // namespace

QQuickImageResponse* ThumbnailProvider::requestImageResponse(const QString& id, const QSize& requestedSize) {
  auto* r = new ThumbnailResponse(QUrl::fromPercentEncoding(id.toUtf8()), requestedSize);
  thumbnailPool()->start(r);
  return r;
}
