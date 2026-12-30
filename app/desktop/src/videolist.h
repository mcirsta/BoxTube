// Video lists for QML (home page, search results, related videos), comments, and the watch, channel and playlist pages, from the core;
// thumbnails and avatars through the core as "image://bt/<encoded url>".
#pragma once
#include <QAbstractListModel>
#include <QStringList>
#include <QQuickAsyncImageProvider>
#include <QSortFilterProxyModel>
#include <QVector>
#include <functional>
#include <memory>
#include <qqmlintegration.h>
#include "boxtube.h"

// The sections of a VideoList in page order (row = the items' shelf): grows as pages are appended.
class SectionList : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("part of a VideoList")
 public:
  enum Role { TitleRole = Qt::UserRole + 1, KindRole };
  explicit SectionList(QObject* parent = nullptr) : QAbstractListModel(parent) {}
  int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : m_titles.size(); }
  QVariant data(const QModelIndex& index, int role) const override {
    if (!index.isValid() || index.row() >= m_titles.size()) return {};
    return role == TitleRole ? QVariant(m_titles.at(index.row())) : role == KindRole ? QVariant(m_kinds.at(index.row())) : QVariant();
  }
  QHash<int, QByteArray> roleNames() const override { return {{TitleRole, "title"}, {KindRole, "kind"}}; }
  void reset(const QStringList& titles, const QStringList& kinds) { beginResetModel(); m_titles = titles; m_kinds = kinds; endResetModel(); }
  void append(const QStringList& titles, const QStringList& kinds) {
    if (titles.size() <= m_titles.size()) return;
    beginInsertRows({}, m_titles.size(), titles.size() - 1); m_titles = titles; m_kinds = kinds; endInsertRows();
  }
 private:
  QStringList m_titles, m_kinds;
};

class VideoList : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString message READ message NOTIFY changed)   // the page's own text when it has no videos
  Q_PROPERTY(bool cookiesWanted READ cookiesWanted NOTIFY changed)   // an empty home, for want of a yes to YouTube's cookies (Account::allowCookies)
  Q_PROPERTY(bool hasMore READ hasMore NOTIFY changed)
  Q_PROPERTY(int count READ count NOTIFY changed)
  Q_PROPERTY(QStringList chips READ chips NOTIFY changed)        // home page topics: "All", "Music", ...
  Q_PROPERTY(int selectedChip READ selectedChip NOTIFY changed)
  // Sections in page order: every item belongs to one (role shelf). Titles ("" for the featured video and plain runs);
  // kinds "list" (the page's own run of results), "shorts", "shelf" (a titled row) or "featured" (a channel's video).
  Q_PROPERTY(QStringList shelves READ shelves NOTIFY changed)
  Q_PROPERTY(QStringList shelfKinds READ shelfKinds NOTIFY changed)
  Q_PROPERTY(SectionList* sections READ sections CONSTANT)   // the same, as a model that grows with the pages
  // The home page's layout rules (0 = off): with this many cards per row, shelves wait until whole rows of the page's
  // own results come before them, as youtube.com places them: at least 2 rows before the first shelf and 1 between
  // shelves (the page's richGridRenderer.reflowOptions, minimumRowsOfVideosAtStart / minimumRowsOfVideosBetweenSections,
  // 2 and 1 on 2026-12-13). A shelf still waiting at the end of the list comes last once there are no more pages.
  Q_PROPERTY(int reflowColumns READ reflowColumns WRITE setReflowColumns NOTIFY changed)
 public:
  // shelf: the section shown in (-1 while a shelf waits for its place); rawShelf: the section in page order
  struct Video { QString id, title, channel, channelId, avatar, duration, views, published, thumbnail, snippet, playlistId; int lengthSeconds = 0, live = 0, shelf = -1, type = 0, position = -1, rawShelf = -1, members = 0; };
  enum Role { IdRole = Qt::UserRole + 1, TitleRole, ChannelRole, ChannelIdRole, AvatarRole, DurationRole, ViewsRole, PublishedRole,
              ThumbnailRole, SnippetRole, LiveRole, ShelfRole, TypeRole, PlaylistIdRole, PositionRole, MembersRole };
  // type: 0 video, 1 Short, 2 playlist; playlistId and playlistIndex: a playlist, or the playlist a video is listed in
  explicit VideoList(QObject* parent = nullptr) : QAbstractListModel(parent), m_sections(new SectionList(this)) {}
  SectionList* sections() const { return m_sections; }
  int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : m_items.size(); }
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  bool busy() const { return m_busy; }
  QString error() const { return m_error; }
  QString message() const { return m_message; }
  bool cookiesWanted() const { return *bt_list_field(m_last, "cookies") != 0; }
  bool hasMore() const { return m_last && bt_list_has_more(m_last); }
  int count() const { return m_items.size(); }
  QStringList chips() const { return m_chips; }
  int selectedChip() const { return m_selectedChip; }
  QStringList shelves() const { return m_shelves; }
  QStringList shelfKinds() const { return m_shelfKinds; }
  int reflowColumns() const { return m_reflowColumns; }
  void setReflowColumns(int n) { if (n != m_reflowColumns) { m_reflowColumns = n; relayout(); emit changed(); } }

  Q_INVOKABLE void home();
  Q_INVOKABLE void subscriptions();   // the signed-in account's subscriptions feed
  Q_INVOKABLE void history();         // its watch history
  Q_INVOKABLE void myPlaylists();     // its playlists: Watch later, Liked videos, its own
  Q_INVOKABLE void myPlaylist(const QString& id);   // the videos of one of them
  Q_INVOKABLE QString playlistTitle(const QString& id) const;   // a playlist item's title in this list
  Q_INVOKABLE void search(const QString& query);
  Q_INVOKABLE void openChip(int index);   // the videos of one topic chip (from the home page's chips)
  Q_INVOKABLE void loadMore();   // the next page, appended; nothing while busy or at the end
  Q_INVOKABLE QVariantMap videoAt(int row) const;   // videoId, playlistId, playlistIndex, type of one row ({} past the end)
  QStringList videoIds() const;   // the videos and Shorts listed, in order (not live ones, not playlists)
  Q_INVOKABLE void clear();

  // A page of results owned elsewhere (the watch page's related videos). owner keeps it alive.
  void reset(std::shared_ptr<void> owner, const bt_list* first, const QString& error);

 signals:
  void changed();

 private:
  void start(int kind, const QString& query, int chip = -1);   // 0 home, 1 search, 2 more, 3 chip, 4 subscriptions,
                                                               // 5 history, 6 the account's playlists, 7 one of them
  void take(std::shared_ptr<void> owner, const bt_list* l, bool append, const QString& error);
  void relayout();   // the sections shown, from the sections in page order and reflowColumns
  QVector<Video> m_items;
  std::shared_ptr<void> m_owner;   // holds m_last
  const bt_list* m_last = nullptr; // the latest page: where the next one comes from
  std::shared_ptr<void> m_chipOwner;   // holds m_chipList: the page whose chips are shown
  const bt_list* m_chipList = nullptr;
  QStringList m_chips, m_shelves, m_shelfKinds, m_rawShelves, m_rawKinds;
  int m_reflowColumns = 0;
  SectionList* m_sections;
  int m_selectedChip = -1;
  int m_ticket = 0;
  bool m_busy = false;
  QString m_error, m_message;
};

// The items of one section of a list.
class ShelfFilter : public QSortFilterProxyModel {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(int shelf READ shelf WRITE setShelf NOTIFY shelfChanged)
 public:
  int shelf() const { return m_shelf; }
  Q_INVOKABLE QStringList shortIds() const;   // the section's Shorts in order, for the Shorts player
  void setShelf(int s) { if (s != m_shelf) { m_shelf = s; invalidateRowsFilter(); emit shelfChanged(); } }
 signals:
  void shelfChanged();
 protected:
  bool filterAcceptsRow(int row, const QModelIndex& parent) const override {
    return sourceModel() && sourceModel()->index(row, 0, parent).data(VideoList::ShelfRole).toInt() == m_shelf;
  }
 private:
  int m_shelf = -1;
};

class WatchPage;

// Comments of a watch page, or the replies to one comment. Pages are appended (loadMore); the order chips ("Top",
// "Newest") reload it.
class CommentList : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(bool loaded READ loaded NOTIFY changed)   // asked for at least once
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY changed)   // "12,129 Comments"
  Q_PROPERTY(bool hasMore READ hasMore NOTIFY changed)
  Q_PROPERTY(int count READ count NOTIFY changed)
  Q_PROPERTY(QStringList chips READ chips NOTIFY changed)
  Q_PROPERTY(int selectedChip READ selectedChip NOTIFY changed)
 public:
  enum Role { IdRole = Qt::UserRole + 1, AuthorRole, ChannelIdRole, AvatarRole, PublishedRole, LikesRole, ReplyCountRole, TextRole,
              CreatorRole, VerifiedRole, HeartedRole, PinnedRole, ReplyRole };
  explicit CommentList(QObject* parent = nullptr) : QAbstractListModel(parent) {}
  int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  bool busy() const { return m_busy; }
  bool loaded() const { return m_loaded; }
  QString error() const { return m_error; }
  QString title() const { return m_title; }
  bool hasMore() const { return m_last && bt_list_has_more(m_last); }
  int count() const { return m_rows.size(); }
  QStringList chips() const { return m_chips; }
  int selectedChip() const { return m_selectedChip; }

  Q_INVOKABLE void loadFor(WatchPage* page);                 // the first page of a watch page's comments
  Q_INVOKABLE void loadReplies(CommentList* from, int row);  // the replies to one of another list's comments
  Q_INVOKABLE void loadMore();
  Q_INVOKABLE void openChip(int index);
  Q_INVOKABLE void clear();

 signals:
  void changed();

 private:
  struct Row { QString id, author, channelId, avatar, published, likes, replyCount, text; bool creator, verified, hearted, pinned, reply;
               std::shared_ptr<void> owner; const bt_list* list; int at; };   // where its replies come from
  using Job = std::function<int(bt_list**)>;
  void start(Job job, bool append, std::shared_ptr<void> keep);
  void take(std::shared_ptr<void> owner, const bt_list* l, bool append, const QString& error);
  QVector<Row> m_rows;
  std::shared_ptr<void> m_owner, m_chipOwner;
  const bt_list* m_last = nullptr; const bt_list* m_chipList = nullptr;
  QStringList m_chips;
  int m_selectedChip = -1, m_ticket = 0;
  bool m_busy = false, m_loaded = false;
  QString m_error, m_title;
};

// A playlist page: header and its videos.
class PlaylistPage : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString playlistId READ playlistId NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY changed)
  Q_PROPERTY(QString owner READ owner NOTIFY changed)
  Q_PROPERTY(QString ownerId READ ownerId NOTIFY changed)
  Q_PROPERTY(QString avatar READ avatar NOTIFY changed)
  Q_PROPERTY(QString videoCount READ videoCount NOTIFY changed)
  Q_PROPERTY(QString views READ views NOTIFY changed)
  Q_PROPERTY(QString updated READ updated NOTIFY changed)
  Q_PROPERTY(QString description READ description NOTIFY changed)
  Q_PROPERTY(QString thumbnail READ thumbnail NOTIFY changed)
  Q_PROPERTY(VideoList* videos READ videos CONSTANT)
 public:
  explicit PlaylistPage(QObject* parent = nullptr) : QObject(parent), m_videos(new VideoList(this)) {}
  bool busy() const { return m_busy; }
  QString error() const { return m_error; }
  QString playlistId() const { return m_id; }
  QString title() const { return f("title"); }
  QString owner() const { return f("owner"); }
  QString ownerId() const { return f("owner_id"); }
  QString avatar() const { return f("avatar"); }
  QString videoCount() const { return f("video_count"); }
  QString views() const { return f("views"); }
  QString updated() const { return f("updated"); }
  QString description() const { return f("description"); }
  QString thumbnail() const { return f("thumbnail"); }
  VideoList* videos() const { return m_videos; }
  Q_INVOKABLE void load(const QString& playlistId);
  Q_INVOKABLE void clear();
 signals:
  void changed();
 private:
  QString f(const char* name) const { return m_page ? QString::fromUtf8(bt_page_field(m_page.get(), name)) : QString(); }
  std::shared_ptr<bt_page> m_page;
  VideoList* m_videos;
  QString m_id, m_error;
  int m_ticket = 0;
  bool m_busy = false;
};

// A channel page: header, tabs, the chosen tab's videos.
class ChannelPage : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString channelId READ channelId NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY changed)
  Q_PROPERTY(QString handle READ handle NOTIFY changed)
  Q_PROPERTY(QString subscribers READ subscribers NOTIFY changed)
  Q_PROPERTY(QString videoCount READ videoCount NOTIFY changed)
  Q_PROPERTY(bool verified READ verified NOTIFY changed)
  Q_PROPERTY(QString avatar READ avatar NOTIFY changed)
  Q_PROPERTY(QString banner READ banner NOTIFY changed)
  Q_PROPERTY(QString description READ description NOTIFY changed)
  Q_PROPERTY(QStringList tabs READ tabs NOTIFY changed)
  Q_PROPERTY(int selectedTab READ selectedTab NOTIFY changed)
  Q_PROPERTY(VideoList* videos READ videos CONSTANT)
 public:
  explicit ChannelPage(QObject* parent = nullptr) : QObject(parent), m_videos(new VideoList(this)) {}
  bool busy() const { return m_busy; }
  QString error() const { return m_error; }
  QString channelId() const { return m_id; }
  QString title() const { return f("title"); }
  QString handle() const { return f("handle"); }
  QString subscribers() const { return f("subscribers"); }
  QString videoCount() const { return f("video_count"); }
  bool verified() const { return f("verified") == QLatin1String("1"); }
  QString avatar() const { return f("avatar"); }
  QString banner() const { return f("banner"); }
  QString description() const { return f("description"); }
  QStringList tabs() const { return m_tabs; }
  int selectedTab() const { return m_selectedTab; }
  VideoList* videos() const { return m_videos; }

  Q_INVOKABLE void load(const QString& channelId);
  Q_INVOKABLE void openTab(int index);
  Q_INVOKABLE void clear();

 signals:
  void changed();

 private:
  void start(const QString& id, int tab);
  QString f(const char* name) const { return m_page ? QString::fromUtf8(bt_page_field(m_page.get(), name)) : QString(); }
  std::shared_ptr<bt_page> m_page;
  VideoList* m_videos;
  QStringList m_tabs;
  int m_selectedTab = -1, m_ticket = 0;
  bool m_busy = false;
  QString m_id, m_error;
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
  Q_PROPERTY(bool hasComments READ hasComments NOTIFY changed)
  Q_PROPERTY(CommentList* comments READ comments CONSTANT)
  // In a playlist: the panel beside the player
  Q_PROPERTY(QString playlistId READ playlistId NOTIFY changed)
  Q_PROPERTY(QString playlistTitle READ playlistTitle NOTIFY changed)
  Q_PROPERTY(QString playlistOwner READ playlistOwner NOTIFY changed)
  Q_PROPERTY(int playlistCount READ playlistCount NOTIFY changed)
  Q_PROPERTY(int playlistIndex READ playlistIndex NOTIFY changed)
  Q_PROPERTY(VideoList* playlist READ playlist CONSTANT)
 public:
  explicit WatchPage(QObject* parent = nullptr) : QObject(parent), m_related(new VideoList(this)), m_playlist(new VideoList(this)), m_comments(new CommentList(this)) {}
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
  bool hasComments() const { return !f("_comments").isEmpty(); }
  CommentList* comments() const { return m_comments; }
  QString playlistId() const { return f("playlist_id"); }
  QString playlistTitle() const { return f("playlist_title"); }
  QString playlistOwner() const { return f("playlist_owner"); }
  int playlistCount() const { return f("playlist_count").toInt(); }
  int playlistIndex() const { const QString s = f("playlist_index"); return s.isEmpty() ? -1 : s.toInt(); }
  VideoList* playlist() const { return m_playlist; }
  std::shared_ptr<bt_page> page() const { return m_page; }

  Q_INVOKABLE void load(const QString& videoId);
  Q_INVOKABLE void loadIn(const QString& videoId, const QString& playlistId, int index);   // a video in a playlist
  Q_INVOKABLE void clear();

 signals:
  void changed();

 private:
  QString f(const char* name) const { return m_page ? QString::fromUtf8(bt_page_field(m_page.get(), name)) : QString(); }
  std::shared_ptr<bt_page> m_page;
  VideoList* m_related;
  VideoList* m_playlist;
  CommentList* m_comments;
  QString m_id, m_error;
  int m_ticket = 0;
  bool m_busy = false;
};

// Thumbnails and avatars: QML asks for "image://bt/" + encodeURIComponent(url); the core downloads them, multiplexed.
class ThumbnailProvider : public QQuickAsyncImageProvider {
 public:
  QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;
};
