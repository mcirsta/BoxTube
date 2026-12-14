import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Qt.labs.qmlmodels
import BoxTube

// A VideoList laid out as youtube.com does, section by section: the page's own runs of results as a grid (one per row
// on the search page), Shorts shelves as a row of tall cards, titled shelves as a row of cards, a channel's featured
// video large. Videos, Shorts and playlists each open their own page.
ColumnLayout {
    id: root
    required property VideoList list
    property bool rows: false   // search results: one per row
    property bool reflow: false   // the home page: shelves placed by youtube.com's layout rules (VideoList.reflowColumns)
    property int maxColumns: 5
    // Cards at least 304 px wide, growing to fill the row (4 per row on a full-screen 1920 px window at 150%, as
    // youtube.com shows them there)
    readonly property int columns: Math.max(1, Math.min(maxColumns, Math.floor((width + 16) / 320)))
    readonly property int cardWidth: Math.floor((width + 16) / columns) - 16
    readonly property int shortColumns: Math.max(2, Math.min(6, Math.floor((width + 16) / 220)))
    readonly property int shortWidth: Math.floor((width + 16) / shortColumns) - 16
    signal open(string videoId, string playlistId, int playlistIndex)
    signal openChannel(string channelId)
    signal openPlaylist(string playlistId)
    signal openShorts(var ids, int at)
    spacing: 24
    Binding { target: root.list; property: "reflowColumns"; value: root.reflow ? root.columns : 0 }

    Repeater {
        model: root.list.sections
        delegate: ColumnLayout {
            id: part
            required property string title
            required property string kind
            required property int index
            Layout.fillWidth: true
            spacing: 12
            ShelfFilter { id: items; sourceModel: root.list; shelf: part.index }

            function short(videoId) { const ids = items.shortIds(); root.openShorts(ids, Math.max(0, ids.indexOf(videoId))) }

            Label {
                visible: part.title.length > 0 && part.kind !== "featured"
                text: part.title
                color: Theme.text
                font.pixelSize: 20
                font.weight: Font.Bold
            }
            Loader {
                Layout.fillWidth: true
                sourceComponent: part.kind === "list" ? (root.rows ? rowsView : gridView)
                               : part.kind === "featured" ? featuredView : shelfView
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border; visible: part.kind === "shorts" || part.kind === "shelf" }

            // ---- the page's own results: a grid of cards (Shorts get narrower columns)
            Component {
                id: gridView
                Flow {
                    spacing: 16
                    Repeater {
                        model: items
                        delegate: DelegateChooser {
                            role: "type"
                            DelegateChoice {
                                roleValue: 1
                                ShortCard { width: root.shortWidth; height: root.shortWidth * 16 / 9 + 80; onOpen: id => part.short(id) }
                            }
                            DelegateChoice {
                                roleValue: 2
                                PlaylistCard {
                                    width: root.cardWidth; height: root.cardWidth * 9 / 16 + 120
                                    onOpenPlaylist: id => root.openPlaylist(id)
                                    onOpenChannel: id => root.openChannel(id)
                                }
                            }
                            DelegateChoice {
                                VideoCard {
                                    required property string playlistId
                                    required property int playlistIndex
                                    mix: playlistId.startsWith("RD")
                                    width: root.cardWidth; height: root.cardWidth * 9 / 16 + 120
                                    onOpen: id => root.open(id, playlistId, playlistIndex)
                                    onOpenChannel: id => root.openChannel(id)
                                }
                            }
                        }
                    }
                }
            }
            // ---- search results: one per row
            Component {
                id: rowsView
                Column {
                    spacing: 16
                    Repeater {
                        model: items
                        delegate: DelegateChooser {
                            role: "type"
                            DelegateChoice {
                                roleValue: 2
                                PlaylistCard {
                                    width: root.width; wide: true
                                    onOpenPlaylist: id => root.openPlaylist(id)
                                    onOpenChannel: id => root.openChannel(id)
                                }
                            }
                            DelegateChoice {
                                SearchRow {
                                    width: root.width
                                    onOpen: id => root.open(id, "", -1)
                                    onOpenChannel: id => root.openChannel(id)
                                }
                            }
                        }
                    }
                }
            }
            // ---- a shelf: one row of cards to scroll sideways
            Component {
                id: shelfView
                ListView {
                    readonly property bool shorts: part.kind === "shorts"
                    // one row of cards as wide as the grid's (more to scroll sideways)
                    readonly property int itemWidth: shorts ? Math.min(root.shortWidth, 240) : root.cardWidth
                    implicitHeight: shorts ? itemWidth * 16 / 9 + 84 : itemWidth * 9 / 16 + 120
                    orientation: ListView.Horizontal
                    spacing: 16
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: items
                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
                    delegate: DelegateChooser {
                        role: "type"
                        DelegateChoice {
                            roleValue: 1
                            ShortCard { width: ListView.view.itemWidth; height: ListView.view.height; onOpen: id => part.short(id) }
                        }
                        DelegateChoice {
                            roleValue: 2
                            PlaylistCard {
                                width: ListView.view.itemWidth; height: ListView.view.height
                                onOpenPlaylist: id => root.openPlaylist(id)
                                onOpenChannel: id => root.openChannel(id)
                            }
                        }
                        DelegateChoice {
                            VideoCard {
                                width: ListView.view.itemWidth; height: ListView.view.height
                                onOpen: id => root.open(id, "", -1)
                                onOpenChannel: id => root.openChannel(id)
                            }
                        }
                    }
                }
            }
            // ---- a channel's featured video: large picture beside title, views and description
            Component {
                id: featuredView
                Column {
                    Repeater {
                        model: items
                        delegate: AbstractButton {
                            id: feat
                            required property string videoId
                            required property string title
                            required property string views
                            required property string published
                            required property string thumbnail
                            required property string snippet
                            width: root.width
                            onClicked: featOpener.click()
                            NewTabOpener { id: featOpener; title: feat.title; onOpen: root.open(feat.videoId, "", -1) }
                            contentItem: RowLayout {
                                spacing: 24
                                Thumbnail {
                                    Layout.preferredWidth: Math.min(424, root.width * 0.4)
                                    Layout.preferredHeight: Layout.preferredWidth * 9 / 16
                                    url: feat.thumbnail
                                    radius: 12
                                }
                                ColumnLayout {
                                    Layout.alignment: Qt.AlignTop
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        Layout.fillWidth: true
                                        text: feat.title
                                        color: Theme.text
                                        font.pixelSize: 18
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        text: [feat.views, feat.published].filter(s => s.length > 0).join(" • ")
                                        color: Theme.secondary
                                        font.pixelSize: 14
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: feat.snippet
                                        color: Theme.text
                                        font.pixelSize: 14
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 6
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
