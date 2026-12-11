#include "videolist.h"
#include "mpvitem.h"
#include <QCoreApplication>
#include <QImage>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>
#include <QUrl>
#include <thread>

QVariant VideoList::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() >= m_items.size()) return {};
  const Video& v = m_items.at(index.row());
  switch (role) {
    case IdRole: return v.id;
    case TitleRole: return v.title;
    case ChannelRole: return v.channel;
    case DurationRole: return v.duration;
    case ViewsRole: return v.views;
    case PublishedRole: return v.published;
    case ThumbnailRole: return v.thumbnail;
    case LiveRole: return v.live;
    default: return {};
  }
}

QHash<int, QByteArray> VideoList::roleNames() const {
  return {{IdRole, "videoId"}, {TitleRole, "title"}, {ChannelRole, "channel"}, {DurationRole, "duration"}, {ViewsRole, "views"},
          {PublishedRole, "published"}, {ThumbnailRole, "thumbnail"}, {LiveRole, "live"}};
}

void VideoList::home() { load(false, QString()); }

void VideoList::search(const QString& query) {
  const QString q = query.trimmed();
  if (!q.isEmpty()) load(true, q);
}

void VideoList::load(bool search, const QString& query) {
  const int ticket = ++m_ticket;
  if (!m_busy) { m_busy = true; emit busyChanged(); }
  QPointer<VideoList> self(this);
  const QByteArray q = query.toUtf8();
  std::thread([self, ticket, search, q] {
    bt_list* l = nullptr;
    const int rc = search ? bt_search(MpvItem::core(), q.constData(), &l) : bt_home(MpvItem::core(), &l);
    const QString err = rc ? QString::fromUtf8(bt_last_error(MpvItem::core())) : QString();
    QVector<Video> items;
    for (int i = 0; i < bt_list_count(l); i++) {
      const bt_item* it = bt_list_item(l, i);
      items.push_back({QString::fromUtf8(it->id), QString::fromUtf8(it->title), QString::fromUtf8(it->channel), QString::fromUtf8(it->duration),
                       QString::fromUtf8(it->views), QString::fromUtf8(it->published), QString::fromUtf8(it->thumbnail), it->length_seconds, it->live});
    }
    bt_list_free(l);
    QMetaObject::invokeMethod(qApp, [self, ticket, items, err] {
      if (!self || ticket != self->m_ticket) return;   // gone, or a newer request
      self->beginResetModel();
      self->m_items = items;
      self->endResetModel();
      self->m_busy = false; emit self->busyChanged();
      if (err != self->m_error) { self->m_error = err; emit self->errorChanged(); }
    }, Qt::QueuedConnection);
  }).detach();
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
    if (bt_image(MpvItem::core(), url.constData(), &data, &size)) m_error = QString::fromUtf8(bt_last_error(MpvItem::core()));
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
  static QThreadPool* pool = [] { auto* p = new QThreadPool; p->setMaxThreadCount(4); return p; }();
  return pool;
}
}  // namespace

QQuickImageResponse* ThumbnailProvider::requestImageResponse(const QString& id, const QSize& requestedSize) {
  auto* r = new ThumbnailResponse(QUrl::fromPercentEncoding(id.toUtf8()), requestedSize);
  thumbnailPool()->start(r);
  return r;
}
