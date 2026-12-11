// Video lists for QML (home page, search results) from the core, plus thumbnails through the core ("image://bt/<url>").
#pragma once
#include <QAbstractListModel>
#include <QQuickAsyncImageProvider>
#include <QVector>
#include <qqmlintegration.h>

class VideoList : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(QString error READ error NOTIFY errorChanged)
 public:
  struct Video { QString id, title, channel, duration, views, published, thumbnail; int lengthSeconds = 0, live = 0; };
  enum Role { IdRole = Qt::UserRole + 1, TitleRole, ChannelRole, DurationRole, ViewsRole, PublishedRole, ThumbnailRole, LiveRole };
  explicit VideoList(QObject* parent = nullptr) : QAbstractListModel(parent) {}
  int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : m_items.size(); }
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  bool busy() const { return m_busy; }
  QString error() const { return m_error; }

  Q_INVOKABLE void home();
  Q_INVOKABLE void search(const QString& query);

 signals:
  void busyChanged();
  void errorChanged();

 private:
  void load(bool search, const QString& query);
  QVector<Video> m_items;
  int m_ticket = 0;
  bool m_busy = false;
  QString m_error;
};

// Thumbnails: QML asks for "image://bt/" + encodeURIComponent(url); the core downloads it on a worker thread.
class ThumbnailProvider : public QQuickAsyncImageProvider {
 public:
  QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;
};
