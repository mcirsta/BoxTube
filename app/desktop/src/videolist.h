// Video lists for QML (home page, search results, related videos) and the watch page's data, from the core;
// thumbnails and avatars through the core as "image://bt/<encoded url>".
#pragma once
#include <QAbstractListModel>
#include <QStringList>
#include <QQuickAsyncImageProvider>
#include <QVector>
#include <memory>
#include <qqmlintegration.h>
#include "boxtube.h"

class VideoList : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString message READ message NOTIFY changed)   // the page's own text when it has no videos
  Q_PROPERTY(bool hasMore READ hasMore NOTIFY changed)
  Q_PROPERTY(int count READ count NOTIFY changed)
  Q_PROPERTY(QStringList chips READ chips NOTIFY changed)        // home page topics: "All", "Music", ...
  Q_PROPERTY(int selectedChip READ selectedChip NOTIFY changed)
 public:
  struct Video { QString id, title, channel, channelId, avatar, duration, views, published, thumbnail, snippet; int lengthSeconds = 0, live = 0; };
  enum Role { IdRole = Qt::UserRole + 1, TitleRole, ChannelRole, ChannelIdRole, AvatarRole, DurationRole, ViewsRole, PublishedRole,
              ThumbnailRole, SnippetRole, LiveRole };
  explicit VideoList(QObject* parent = nullptr) : QAbstractListModel(parent) {}
  int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : m_items.size(); }
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  bool busy() const { return m_busy; }
  QString error() const { return m_error; }
  QString message() const { return m_message; }
  bool hasMore() const { return m_last && bt_list_has_more(m_last); }
  int count() const { return m_items.size(); }
  QStringList chips() const { return m_chips; }
  int selectedChip() const { return m_selectedChip; }

  Q_INVOKABLE void home();
  Q_INVOKABLE void search(const QString& query);
  Q_INVOKABLE void openChip(int index);   // the videos of one topic chip (from the home page's chips)
  Q_INVOKABLE void loadMore();   // the next page, appended; nothing while busy or at the end
  Q_INVOKABLE void clear();

  // A page of results owned elsewhere (the watch page's related videos). owner keeps it alive.
  void reset(std::shared_ptr<void> owner, const bt_list* first, const QString& error);

 signals:
  void changed();

 private:
  void start(int kind, const QString& query, int chip = -1);   // 0 home, 1 search, 2 more, 3 chip
  void take(std::shared_ptr<void> owner, const bt_list* l, bool append, const QString& error);
  QVector<Video> m_items;
  std::shared_ptr<void> m_owner;   // holds m_last
  const bt_list* m_last = nullptr; // the latest page: where the next one comes from
  std::shared_ptr<void> m_chipOwner;   // holds m_chipList: the page whose chips are shown
  const bt_list* m_chipList = nullptr;
  QStringList m_chips;
  int m_selectedChip = -1;
  int m_ticket = 0;
  bool m_busy = false;
  QString m_error, m_message;
};

// The watch page around the player: title, counts, channel, description, related videos.
class WatchPage : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString videoId READ videoId NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY changed)
  Q_PROPERTY(QString views READ views NOTIFY changed)
  Q_PROPERTY(QString shortViews READ shortViews NOTIFY changed)
  Q_PROPERTY(QString date READ date NOTIFY changed)
  Q_PROPERTY(QString relativeDate READ relativeDate NOTIFY changed)
  Q_PROPERTY(QString likes READ likes NOTIFY changed)
  Q_PROPERTY(QString channel READ channel NOTIFY changed)
  Q_PROPERTY(QString channelId READ channelId NOTIFY changed)
  Q_PROPERTY(QString avatar READ avatar NOTIFY changed)
  Q_PROPERTY(QString subscribers READ subscribers NOTIFY changed)
  Q_PROPERTY(bool verified READ verified NOTIFY changed)
  Q_PROPERTY(QString description READ description NOTIFY changed)
  Q_PROPERTY(VideoList* related READ related CONSTANT)
 public:
  explicit WatchPage(QObject* parent = nullptr) : QObject(parent), m_related(new VideoList(this)) {}
  bool busy() const { return m_busy; }
  QString error() const { return m_error; }
  QString videoId() const { return m_id; }
  QString title() const { return f("title"); }
  QString views() const { return f("views"); }
  QString shortViews() const { return f("short_views"); }
  QString date() const { return f("date"); }
  QString relativeDate() const { return f("relative_date"); }
  QString likes() const { return f("likes"); }
  QString channel() const { return f("channel"); }
  QString channelId() const { return f("channel_id"); }
  QString avatar() const { return f("avatar"); }
  QString subscribers() const { return f("subscribers"); }
  bool verified() const { return f("verified") == QLatin1String("1"); }
  QString description() const { return f("description"); }
  VideoList* related() const { return m_related; }

  Q_INVOKABLE void load(const QString& videoId);
  Q_INVOKABLE void clear();

 signals:
  void changed();

 private:
  QString f(const char* name) const { return m_page ? QString::fromUtf8(bt_page_field(m_page.get(), name)) : QString(); }
  std::shared_ptr<bt_page> m_page;
  VideoList* m_related;
  QString m_id, m_error;
  int m_ticket = 0;
  bool m_busy = false;
};

// Thumbnails and avatars: QML asks for "image://bt/" + encodeURIComponent(url); the core downloads on a worker thread.
class ThumbnailProvider : public QQuickAsyncImageProvider {
 public:
  QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;
};
