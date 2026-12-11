import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import BoxTube

// A channel, laid out as on youtube.com: banner, avatar and name, handle / subscribers / video count, description,
// tabs; the Home tab as shelves of videos, the Videos and Live tabs as a grid with sort chips.
Item {
    id: root
    required property ChannelPage page
    signal open(string videoId)
    signal openChannel(string channelId)
    readonly property int contentWidth: Math.min(1284, width - 48)
    readonly property int columns: Math.max(1, Math.min(4, Math.floor((contentWidth + 16) / 300)))
    readonly property int cardWidth: Math.floor((contentWidth + 16) / columns) - 16

    function scrollTop() { flick.contentY = 0 }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        onContentYChanged: if (root.page.videos.shelves.length === 0 && contentY + height > contentHeight - 800) root.page.videos.loadMore()

        ColumnLayout {
            id: column
            x: (flick.width - root.contentWidth) / 2
            y: 16
            width: root.contentWidth
            spacing: 16

            RoundedImage {
                visible: root.page.banner.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.round(width / 6.2)
                url: root.page.banner
                radius: 16
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 16
                visible: root.page.title.length > 0
                RoundedImage {
                    Layout.preferredWidth: 160
                    Layout.preferredHeight: 160
                    Layout.alignment: Qt.AlignTop
                    url: root.page.avatar
                    radius: 80
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: root.page.title + (root.page.verified ? "  ✓" : "")
                        color: Theme.text
                        font.pixelSize: 36
                        font.weight: Font.Bold
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        text: [root.page.handle, root.page.subscribers, root.page.videoCount].filter(s => s.length > 0).join(" • ")
                        color: Theme.secondary
                        font.pixelSize: 14
                        wrapMode: Text.Wrap
                    }
                    Label {
                        id: about
                        property bool open: false
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: root.page.description
                        color: Theme.secondary
                        font.pixelSize: 14
                        wrapMode: Text.Wrap
                        maximumLineCount: open ? 1000 : 1
                        elide: Text.ElideRight
                        TapHandler { onTapped: about.open = !about.open }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                }
            }

            // tabs
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                visible: root.page.tabs.length > 0
                Row {
                    spacing: 24
                    Repeater {
                        model: root.page.tabs
                        delegate: AbstractButton {
                            id: tab
                            required property string modelData
                            required property int index
                            readonly property bool selected: index === root.page.selectedTab
                            height: 48
                            hoverEnabled: true
                            onClicked: if (!selected) root.page.openTab(index)
                            contentItem: Label {
                                text: tab.modelData
                                color: tab.selected || tab.hovered ? Theme.text : Theme.secondary
                                font.pixelSize: 16
                                font.weight: Font.Medium
                                verticalAlignment: Text.AlignVCenter
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 2
                                color: Theme.text
                                visible: tab.selected || tab.hovered
                                opacity: tab.selected ? 1 : 0.4
                            }
                        }
                    }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }
            }

            // sort chips (Videos, Live)
            Row {
                spacing: 12
                visible: root.page.videos.chips.length > 0
                Repeater {
                    model: root.page.videos.chips
                    delegate: AbstractButton {
                        id: chip
                        required property string modelData
                        required property int index
                        readonly property bool selected: index === root.page.videos.selectedChip
                        height: 32
                        leftPadding: 12
                        rightPadding: 12
                        hoverEnabled: true
                        onClicked: if (!selected) root.page.videos.openChip(index)
                        background: Rectangle { radius: 8; color: chip.selected ? Theme.text : chip.hovered ? Theme.hover : Theme.tint }
                        contentItem: Label {
                            text: chip.modelData
                            color: chip.selected ? Theme.background : Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            // Home tab: the featured video, then one row of cards per shelf
            Repeater {
                model: root.page.videos.shelves
                delegate: ColumnLayout {
                    id: shelf
                    required property string modelData
                    required property int index
                    readonly property bool featured: root.page.videos.shelfKinds[index] === "featured"
                    Layout.fillWidth: true
                    spacing: 12
                    ShelfFilter { id: shelfVideos; sourceModel: root.page.videos; shelf: shelf.index }
                    Label {
                        visible: !shelf.featured
                        text: shelf.modelData
                        color: Theme.text
                        font.pixelSize: 20
                        font.weight: Font.Bold
                    }
                    // featured: large thumbnail beside title, views and description
                    Repeater {
                        model: shelf.featured ? shelfVideos : null
                        delegate: AbstractButton {
                            id: feat
                            required property string videoId
                            required property string title
                            required property string views
                            required property string published
                            required property string thumbnail
                            required property string snippet
                            Layout.fillWidth: true
                            onClicked: root.open(videoId)
                            contentItem: RowLayout {
                                spacing: 24
                                Thumbnail {
                                    Layout.preferredWidth: Math.min(424, root.contentWidth * 0.4)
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
                    ListView {
                        visible: !shelf.featured
                        Layout.fillWidth: true
                        Layout.preferredHeight: visible ? 140 + (210 - 0) * 9 / 16 + 8 : 0
                        orientation: ListView.Horizontal
                        spacing: 8
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: shelf.featured ? null : shelfVideos
                        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
                        delegate: VideoCard {
                            width: 210
                            height: ListView.view ? ListView.view.height : 0
                            onOpen: id => root.open(id)
                            onOpenChannel: id => root.openChannel(id)
                        }
                    }
                    Rectangle { Layout.fillWidth: true; Layout.topMargin: 8; height: 1; color: Theme.border }
                }
            }

            // Videos and Live tabs: a grid
            Flow {
                Layout.fillWidth: true
                visible: root.page.videos.shelves.length === 0
                spacing: 16
                Repeater {
                    model: root.page.videos.shelves.length === 0 ? root.page.videos : null
                    delegate: VideoCard {
                        width: root.cardWidth
                        height: root.cardWidth * 9 / 16 + 120
                        onOpen: id => root.open(id)
                        onOpenChannel: id => root.openChannel(id)
                    }
                }
            }

            BusyIndicator {
                Layout.alignment: Qt.AlignHCenter
                running: root.page.busy || root.page.videos.busy
                visible: running
            }
            Label {
                visible: root.page.error.length > 0
                text: root.page.error
                color: Theme.secondary
            }
        }
    }
}
