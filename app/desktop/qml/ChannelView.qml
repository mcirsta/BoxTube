import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import BoxTube

// A channel, laid out as on youtube.com: banner, avatar and name, handle / subscribers / video count, description,
// tabs; the Home tab as shelves, the Videos, Shorts, Live and Playlists tabs as a grid with sort chips.
Item {
    id: root
    required property ChannelPage page
    signal open(string videoId, string playlistId, int playlistIndex)
    signal openChannel(string channelId)
    signal openPlaylist(string playlistId)
    signal openShorts(var ids, int at)
    readonly property int contentWidth: Math.min(1284, width - 48)

    property alias flick: flick
    function scrollTop() { flick.contentY = 0 }

    WheelScroll { view: flick }   // browser-like wheel steps
    Flickable {
        id: flick
        acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        onContentYChanged: if (contentY + height > contentHeight - 800) root.page.videos.loadMore()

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

            // the tab's videos: Home as shelves (featured video, rows of cards, Shorts), the other tabs as a grid
            Sections {
                Layout.fillWidth: true
                list: root.page.videos
                maxColumns: 4
                onOpen: (id, list, index) => root.open(id, list, index)
                onOpenChannel: id => root.openChannel(id)
                onOpenPlaylist: id => root.openPlaylist(id)
                onOpenShorts: (ids, at) => root.openShorts(ids, at)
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
