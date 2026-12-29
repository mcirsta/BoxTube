#include "videolist.h"
#include "playeritem.h"
#include <QCoreApplication>
#include <QImage>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>
#include <QPainter>
#include <QRegularExpression>
#include <QUrl>
#include <QHash>
#include <cstring>
#include <memory>
#include <mutex>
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
    case TypeRole: return v.type;
    case PlaylistIdRole: return v.playlistId;
    case PositionRole: return v.position;
    case MembersRole: return v.members != 0;
    default: return {};
  }
}

QHash<int, QByteArray> VideoList::roleNames() const {
  return {{IdRole, "videoId"}, {TitleRole, "title"}, {ChannelRole, "channel"}, {ChannelIdRole, "channelId"}, {AvatarRole, "avatar"},
          {DurationRole, "duration"}, {ViewsRole, "views"}, {PublishedRole, "published"}, {ThumbnailRole, "thumbnail"},
          {SnippetRole, "snippet"}, {LiveRole, "live"}, {ShelfRole, "shelf"}, {TypeRole, "type"}, {PlaylistIdRole, "playlistId"},
          {PositionRole, "playlistIndex"}, {MembersRole, "members"}};
}

void VideoList::home() { start(0, QString()); }
void VideoList::subscriptions() { start(4, QString()); }
void VideoList::history() { start(5, QString()); }
void VideoList::myPlaylists() { start(6, QString()); }
void VideoList::myPlaylist(const QString& id) { if (!id.isEmpty()) start(7, id); }
QString VideoList::playlistTitle(const QString& id) const {
  for (const Video& v : m_items) if (v.type == 2 && v.playlistId == id) return v.title;
  return id == QLatin1String("WL") ? QStringLiteral("Watch later") : id == QLatin1String("LL") ? QStringLiteral("Liked videos") : QString();
}
void VideoList::search(const QString& query) { const QString q = query.trimmed(); if (!q.isEmpty()) start(1, q); }
void VideoList::openChip(int index) {
  if (!m_chipList || index < 0 || index >= m_chips.size()) return;
  m_selectedChip = index;
  start(3, QString(), index);
}

void VideoList::relayout() {
  QStringList titles, kinds;
  QVector<int> shelfOf(m_items.size(), -1);
  QVector<int> placed(m_rawShelves.size(), -1);   // raw section -> shown section (shelves)
  const int cols = m_reflowColumns;
  if (cols <= 0) { titles = m_rawShelves; kinds = m_rawKinds; for (int i = 0; i < m_items.size(); i++) shelfOf[i] = m_items[i].rawShelf; }
  else {
    // Walk the page in order: results fill the current run; a shelf waits in line until the run since the last shelf
    // has whole rows, at least 2 before the first shelf and 1 between shelves.
    QVector<int> waiting;
    int run = -1, inRun = 0, need = 2 * cols;
    auto place = [&] {
      while (!waiting.isEmpty() && inRun >= need && inRun % cols == 0) {
        const int r = waiting.takeFirst();
        titles << m_rawShelves[r]; kinds << m_rawKinds[r]; placed[r] = titles.size() - 1;
        run = -1; inRun = 0; need = cols;
      }
    };
    for (int i = 0; i < m_items.size(); i++) {
      const int r = m_items[i].rawShelf;
      if (r < 0 || r >= m_rawKinds.size()) continue;
      if (m_rawKinds[r] == QLatin1String("list")) {
        if (run < 0) { titles << QString(); kinds << QStringLiteral("list"); run = titles.size() - 1; }
        shelfOf[i] = run; inRun++;
        place();
      } else if (placed[r] < 0 && !waiting.contains(r)) { waiting << r; place(); }
    }
    if (!hasMore()) for (int r : waiting) { titles << m_rawShelves[r]; kinds << m_rawKinds[r]; placed[r] = titles.size() - 1; }
    for (int i = 0; i < m_items.size(); i++) {
      const int r = m_items[i].rawShelf;
      if (r >= 0 && r < m_rawKinds.size() && m_rawKinds[r] != QLatin1String("list")) shelfOf[i] = placed[r];
    }
  }
  // Pages appended at the end only add sections: the model grows. Otherwise (other columns) it starts again.
  bool grows = titles.size() >= m_shelves.size();
  for (int i = 0; grows && i < m_shelves.size(); i++) grows = titles[i] == m_shelves[i] && kinds[i] == m_shelfKinds[i];
  m_shelves = titles; m_shelfKinds = kinds;
  if (grows) m_sections->append(m_shelves, m_shelfKinds); else m_sections->reset(m_shelves, m_shelfKinds);
  for (int i = 0; i < m_items.size(); i++)
    if (m_items[i].shelf != shelfOf[i]) { m_items[i].shelf = shelfOf[i]; emit dataChanged(index(i), index(i), {ShelfRole}); }
}

void VideoList::loadMore() { if (!m_busy && hasMore()) start(2, QString()); }

void VideoList::clear() {
  ++m_ticket;
  beginResetModel(); m_items.clear(); endResetModel();
  m_owner.reset(); m_last = nullptr; m_busy = false; m_error.clear(); m_message.clear();
  m_chipOwner.reset(); m_chipList = nullptr; m_chips.clear(); m_selectedChip = -1;
  m_shelves.clear(); m_shelfKinds.clear(); m_rawShelves.clear(); m_rawKinds.clear(); m_sections->reset({}, {});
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
  if (kind == 0) { m_chipOwner.reset(); m_chipList = nullptr; m_chips.clear(); m_selectedChip = -1; }   // the new home brings its own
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
    const int rc = kind == 0 ? bt_home(PlayerItem::core(), &l) : kind == 4 ? bt_subscriptions(PlayerItem::core(), &l) : kind == 1 ? bt_search(PlayerItem::core(), q.constData(), &l)
                 : kind == 5 ? bt_history(PlayerItem::core(), &l) : kind == 6 ? bt_my_playlists(PlayerItem::core(), &l) : kind == 7 ? bt_my_playlist(PlayerItem::core(), q.constData(), &l)
                 : kind == 3 ? bt_list_chip_open(PlayerItem::core(), from, chip, &l) : bt_list_more(PlayerItem::core(), from, &l);
    const QString err = rc ? u8(bt_last_error(PlayerItem::core())) : QString();
    std::shared_ptr<void> owner(l, [](void* p) { bt_list_free((bt_list*)p); });
    QMetaObject::invokeMethod(qApp, [self, ticket, kind, owner, l, err] {
      if (!self || ticket != self->m_ticket) return;   // gone, or a newer request
      self->m_busy = false;
      self->take(owner, l, kind == 2, err);
    }, Qt::QueuedConnection);
  }).detach();
}

void VideoList::take(std::shared_ptr<void> owner, const bt_list* l, bool append, const QString& error) {
  // Sections: each page numbers its own shelves; here every item gets a section of the whole list, in page order.
  // Results outside a shelf (and the core's "list" runs) continue the plain run before them, or start one.
  if (!append) { m_rawShelves.clear(); m_rawKinds.clear(); }
  QHash<int, int> map;
  int last = m_rawShelves.size() - 1;
  QVector<Video> add;
  for (int i = 0; i < bt_list_count(l); i++) {
    const bt_item* it = bt_list_item(l, i);
    const char* kind = "";
    const QString title = it->shelf >= 0 ? u8(bt_list_shelf(l, it->shelf, &kind)) : QString();
    int sec;
    if (it->shelf < 0 || !strcmp(kind, "list")) {
      if (last >= 0 && m_rawKinds[last] == QLatin1String("list")) sec = last;
      else { m_rawShelves << QString(); m_rawKinds << QStringLiteral("list"); sec = m_rawShelves.size() - 1; }
    } else {
      if (!map.contains(it->shelf)) { m_rawShelves << title; m_rawKinds << u8(kind); map[it->shelf] = m_rawShelves.size() - 1; }
      sec = map[it->shelf];
    }
    last = sec;
    add.push_back({u8(it->id), u8(it->title), u8(it->channel), u8(it->channel_id), u8(it->channel_avatar), u8(it->duration), u8(it->views),
                   u8(it->published), u8(it->thumbnail), u8(it->snippet), u8(it->playlist_id), it->length_seconds, it->live, -1, it->type, it->index, sec, it->members});
  }
  if (l || !append) { m_owner = owner; m_last = l; }   // a failed "more" keeps the page it came from (hasMore for relayout)
  if (append) {
    if (!add.isEmpty()) { beginInsertRows({}, m_items.size(), m_items.size() + add.size() - 1); m_items += add; endInsertRows(); }
  } else {
    m_shelves.clear(); m_shelfKinds.clear(); m_sections->reset({}, {});
    beginResetModel(); m_items = add; endResetModel();
    m_message = u8(bt_list_message(l));
  }
  relayout();
  if (bt_list_chip_count(l) > 0) {   // a page with its own chips (the home page): these are the ones shown
    m_chips.clear(); m_selectedChip = -1;
    for (int i = 0; i < bt_list_chip_count(l); i++) { int sel = 0; m_chips << u8(bt_list_chip(l, i, &sel)); if (sel) m_selectedChip = i; }
    m_chipOwner = owner; m_chipList = l;
  }
  m_error = error;
  emit changed();
}

void WatchPage::load(const QString& videoId) { loadIn(videoId, QString(), -1); }
void WatchPage::loadIn(const QString& videoId, const QString& playlistId, int index) {
  if (videoId.isEmpty()) return;
  const int ticket = ++m_ticket;
  m_id = videoId; m_page.reset(); m_error.clear(); m_busy = true;
  m_related->clear(); m_comments->clear();
  if (playlistId.isEmpty()) m_playlist->clear();   // in a playlist the panel stays until the next page replaces it
  emit changed();
  QPointer<WatchPage> self(this);
  const QByteArray id = videoId.toUtf8(), list = playlistId.toUtf8();
  std::thread([self, ticket, id, list, index] {
    bt_page* p = nullptr;
    const int rc = list.isEmpty() ? bt_watch(PlayerItem::core(), id.constData(), &p) : bt_watch_in(PlayerItem::core(), id.constData(), list.constData(), index, &p);
    const QString err = rc ? u8(bt_last_error(PlayerItem::core())) : QString();
    std::shared_ptr<bt_page> page(p, bt_page_free);
    QMetaObject::invokeMethod(qApp, [self, ticket, page, err] {
      if (!self || ticket != self->m_ticket) return;
      self->m_page = page; self->m_error = err; self->m_busy = false;
      self->m_related->reset(page, page ? bt_page_related(page.get()) : nullptr, err);
      self->m_playlist->reset(page, page ? bt_page_playlist(page.get()) : nullptr, QString());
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
    const int rc = from ? bt_channel_tab(PlayerItem::core(), from.get(), tab, &p) : bt_channel(PlayerItem::core(), idUtf8.constData(), &p);
    const QString err = rc ? u8(bt_last_error(PlayerItem::core())) : QString();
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
  m_related->clear(); m_playlist->clear(); m_comments->clear();
  emit changed();
}

QStringList VideoList::videoIds() const {
  QStringList ids;
  for (const Video& v : m_items) if (v.type != 2 && v.live == 0 && !v.id.isEmpty() && !ids.contains(v.id)) ids << v.id;
  return ids;
}

QVariantMap VideoList::videoAt(int row) const {
  if (row < 0 || row >= m_items.size()) return {};
  const Video& v = m_items.at(row);
  return {{"videoId", v.id}, {"playlistId", v.playlistId}, {"playlistIndex", v.position}, {"type", v.type}};
}

QStringList ShelfFilter::shortIds() const {
  QStringList ids;
  for (int i = 0; i < rowCount(); i++) { const QModelIndex x = index(i, 0); if (x.data(VideoList::TypeRole).toInt() == 1) ids << x.data(VideoList::IdRole).toString(); }
  return ids;
}

// ---- comments
QVariant CommentList::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() >= m_rows.size()) return {};
  const Row& r = m_rows.at(index.row());
  switch (role) {
    case IdRole: return r.id; case AuthorRole: return r.author; case ChannelIdRole: return r.channelId; case AvatarRole: return r.avatar;
    case PublishedRole: return r.published; case LikesRole: return r.likes; case ReplyCountRole: return r.replyCount; case TextRole: return r.text;
    case CreatorRole: return r.creator; case VerifiedRole: return r.verified; case HeartedRole: return r.hearted; case PinnedRole: return r.pinned;
    case ReplyRole: return r.reply;
    default: return {};
  }
}
QHash<int, QByteArray> CommentList::roleNames() const {
  return {{IdRole, "commentId"}, {AuthorRole, "author"}, {ChannelIdRole, "channelId"}, {AvatarRole, "avatar"}, {PublishedRole, "published"},
          {LikesRole, "likes"}, {ReplyCountRole, "replyCount"}, {TextRole, "text"}, {CreatorRole, "creator"}, {VerifiedRole, "verified"},
          {HeartedRole, "hearted"}, {PinnedRole, "pinned"}, {ReplyRole, "reply"}};
}
void CommentList::loadFor(WatchPage* page) {
  const std::shared_ptr<bt_page> p = page ? page->page() : nullptr;
  if (!p || !*bt_page_field(p.get(), "_comments")) return;
  m_loaded = true; m_title.clear(); m_chips.clear(); m_selectedChip = -1; m_chipOwner.reset(); m_chipList = nullptr;
  start([p](bt_list** out) { return bt_page_comments(PlayerItem::core(), p.get(), out); }, false, p);
}
void CommentList::loadReplies(CommentList* from, int row) {
  if (!from || row < 0 || row >= from->m_rows.size()) return;
  const Row r = from->m_rows.at(row);
  m_loaded = true;
  start([r](bt_list** out) { return bt_comment_replies(PlayerItem::core(), r.list, r.at, out); }, false, r.owner);
}
void CommentList::loadMore() {
  if (m_busy || !hasMore()) return;
  const bt_list* l = m_last;
  start([l](bt_list** out) { return bt_list_more(PlayerItem::core(), l, out); }, true, m_owner);
}
void CommentList::openChip(int index) {
  if (!m_chipList || index < 0 || index >= m_chips.size() || index == m_selectedChip) return;
  m_selectedChip = index;
  const bt_list* l = m_chipList;
  start([l, index](bt_list** out) { return bt_list_chip_open(PlayerItem::core(), l, index, out); }, false, m_chipOwner);
}
void CommentList::clear() {
  ++m_ticket;
  beginResetModel(); m_rows.clear(); endResetModel();
  m_owner.reset(); m_last = nullptr; m_chipOwner.reset(); m_chipList = nullptr; m_chips.clear(); m_selectedChip = -1;
  m_busy = false; m_loaded = false; m_error.clear(); m_title.clear();
  emit changed();
}
void CommentList::start(Job job, bool append, std::shared_ptr<void> keep) {
  const int ticket = ++m_ticket;
  if (!append) { beginResetModel(); m_rows.clear(); endResetModel(); m_owner.reset(); m_last = nullptr; }
  m_busy = true; m_error.clear();
  emit changed();
  QPointer<CommentList> self(this);
  std::thread([self, ticket, job, keep, append] {
    bt_list* l = nullptr;
    const int rc = job(&l);
    const QString err = rc ? u8(bt_last_error(PlayerItem::core())) : QString();
    std::shared_ptr<void> owner(l, [](void* p) { bt_list_free((bt_list*)p); });
    QMetaObject::invokeMethod(qApp, [self, ticket, owner, l, err, append] {
      if (!self || ticket != self->m_ticket) return;
      self->m_busy = false;
      self->take(owner, l, append, err);
    }, Qt::QueuedConnection);
  }).detach();
}
void CommentList::take(std::shared_ptr<void> owner, const bt_list* l, bool append, const QString& error) {
  QVector<Row> add;
  for (int i = 0; i < bt_list_comment_count(l); i++) {
    const bt_comment* c = bt_list_comment(l, i);
    add.push_back({u8(c->id), u8(c->author), u8(c->channel_id), u8(c->avatar), u8(c->published), u8(c->likes), u8(c->reply_count), u8(c->text),
                   c->creator != 0, c->verified != 0, c->hearted != 0, c->pinned != 0, c->reply != 0, owner, l, i});
  }
  if (!add.isEmpty()) { beginInsertRows({}, m_rows.size(), m_rows.size() + add.size() - 1); m_rows += add; endInsertRows(); }
  if (*bt_list_field(l, "count")) m_title = u8(bt_list_field(l, "count"));
  if (bt_list_chip_count(l) > 0) {
    m_chips.clear(); m_selectedChip = -1;
    for (int i = 0; i < bt_list_chip_count(l); i++) { int sel = 0; m_chips << u8(bt_list_chip(l, i, &sel)); if (sel) m_selectedChip = i; }
    m_chipOwner = owner; m_chipList = l;
  }
  if (l || !append) { m_owner = std::move(owner); m_last = l; }
  m_error = error;
  emit changed();
}

// ---- playlist page
void PlaylistPage::load(const QString& playlistId) {
  if (playlistId.isEmpty()) return;
  const int ticket = ++m_ticket;
  m_id = playlistId; m_page.reset(); m_error.clear(); m_busy = true;
  m_videos->clear();
  emit changed();
  QPointer<PlaylistPage> self(this);
  const QByteArray id = playlistId.toUtf8();
  std::thread([self, ticket, id] {
    bt_page* p = nullptr;
    const int rc = bt_playlist(PlayerItem::core(), id.constData(), &p);
    const QString err = rc ? u8(bt_last_error(PlayerItem::core())) : QString();
    std::shared_ptr<bt_page> page(p, bt_page_free);
    QMetaObject::invokeMethod(qApp, [self, ticket, page, err] {
      if (!self || ticket != self->m_ticket) return;
      self->m_page = page; self->m_error = err; self->m_busy = false;
      self->m_videos->reset(page, page ? bt_page_list(page.get()) : nullptr, err);
      emit self->changed();
    }, Qt::QueuedConnection);
  }).detach();
}
void PlaylistPage::clear() {
  ++m_ticket;
  m_id.clear(); m_page.reset(); m_error.clear(); m_busy = false;
  m_videos->clear();
  emit changed();
}

namespace {
QThreadPool* thumbnailPool() {   // decoding the downloaded pictures
  static QThreadPool* pool = new QThreadPool;
  return pool;
}

class ThumbnailResponse;
// What a picture's request shares with the threads working for it, which may finish after the response is gone.
struct Picture : std::enable_shared_from_this<Picture> {
  std::recursive_mutex mu;
  ThumbnailResponse* owner = nullptr;   // null once the response is destroyed
  bool sent = false;                    // finished emitted
  int width = 0;
  int height = 0, radius = 0;           // with a height: cut to width x height, the corners' radius in thousandths of the width (RoundedImage.qml)
  void deliver(const QImage& image, const QString& error);
};

// A thumbnail or avatar: the core downloads it (all pictures in flight share one HTTP/2 connection per site), a pool
// thread decodes it. A picture scrolled out of view is cancelled.
class ThumbnailResponse : public QQuickImageResponse {
 public:
  ThumbnailResponse(const QString& url, QSize size, int radius) : m_p(std::make_shared<Picture>()) {
    m_p->owner = this;
    m_p->width = size.width() > 0 ? size.width() : 0;
    if (radius >= 0 && size.width() > 0 && size.height() > 0) { m_p->height = size.height(); m_p->radius = radius; }
    const QByteArray u = url.toUtf8();
    m_handle = bt_image_start(PlayerItem::core(), u.constData(), m_p->width, &ThumbnailResponse::arrived, m_p.get());
    if (!m_handle) {
      const QString err = u8(bt_last_error(PlayerItem::core()));
      std::shared_ptr<Picture> p = m_p;
      thumbnailPool()->start([p, err] { p->deliver(QImage(), err); });
    }
  }
  ~ThumbnailResponse() override {
    bt_image_cancel(PlayerItem::core(), m_handle);   // no more callbacks after this
    std::lock_guard<std::recursive_mutex> l(m_p->mu);
    m_p->owner = nullptr;
  }
  QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
  QString errorString() const override { return m_error; }
  void cancel() override {
    bt_image_cancel(PlayerItem::core(), m_handle);
    std::lock_guard<std::recursive_mutex> l(m_p->mu);
    if (!m_p->sent) { m_p->sent = true; emit finished(); }
  }
 private:
  friend struct Picture;
  // on the core's network thread: hand the bytes to a pool thread
  static void arrived(void* user, int failed, const unsigned char* data, size_t size, const char* error) {
    std::shared_ptr<Picture> p = ((Picture*)user)->shared_from_this();
    const QByteArray bytes = failed ? QByteArray() : QByteArray((const char*)data, qsizetype(size));
    const QString err = failed ? u8(error) : QString();
    thumbnailPool()->start([p, bytes, err] {
      if (!err.isEmpty()) { p->deliver(QImage(), err); return; }
      QImage image = QImage::fromData(bytes);
      if (image.isNull()) { p->deliver(QImage(), QStringLiteral("picture could not be decoded")); return; }
      if (p->height > 0) {
        // Filling width x height (cropped about the centre), with the corners cut here: the page then shows a plain
        // image, where a mask and an effect for every picture cost about 30 MB a page.
        const QSize box(p->width, p->height);
        image = image.scaled(box, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        QImage out(box, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        QBrush brush(image);
        brush.setTransform(QTransform::fromTranslate((box.width() - image.width()) / 2.0, (box.height() - image.height()) / 2.0));
        QPainter painter(&out);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(brush);
        const qreal r = qMin(p->radius * box.width() / 1000.0, qMin(box.width(), box.height()) / 2.0);
        painter.drawRoundedRect(QRectF(QPointF(0, 0), box), r, r);
        painter.end();
        image = out;
      } else if (p->width > 0 && p->width < image.width()) image = image.scaledToWidth(p->width, Qt::SmoothTransformation);
      p->deliver(image, QString());
    });
  }
  std::shared_ptr<Picture> m_p;
  unsigned long long m_handle = 0;
  QImage m_image;
  QString m_error;
};

void Picture::deliver(const QImage& image, const QString& error) {
  std::lock_guard<std::recursive_mutex> l(mu);
  if (!owner || sent) return;
  sent = true;
  owner->m_image = image; owner->m_error = error;
  emit owner->finished();
}
}  // namespace

QQuickImageResponse* ThumbnailProvider::requestImageResponse(const QString& id, const QSize& requestedSize) {
  // "r<radius>/<address>": cut to the requested size with rounded corners, the radius in thousandths of the width
  // (Qt asks for the size in device pixels, so a radius in pixels would not match); "<address>": as it is, at most
  // that wide
  static const QRegularExpression rounded(QStringLiteral("^r(\\d+)/"));
  const QRegularExpressionMatch m = rounded.match(id);
  return new ThumbnailResponse(QUrl::fromPercentEncoding(id.mid(m.capturedLength()).toUtf8()), requestedSize, m.hasMatch() ? m.captured(1).toInt() : -1);
}
