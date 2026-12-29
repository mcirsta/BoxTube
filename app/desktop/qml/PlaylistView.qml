import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import BoxTube

// A playlist, laid out as on youtube.com: its picture, title, owner, counts and description on a card at the left
// (above on a narrow window), "Play all"; the numbered videos beside it.
Item {
    id: root
    required property PlaylistPage page
    signal openIn(string videoId, string playlistId, int playlistIndex)
    signal openChannel(string channelId)
    readonly property bool wide: width >= 1000

    property alias flick: flick
    function scrollTop() { flick.contentY = 0 }
    function playAll() {
        const v = root.page.videos.videoAt(0)
        if (v.videoId) root.openIn(v.videoId, root.page.playlistId, v.playlistIndex >= 0 ? v.playlistIndex : 0)
    }

    WheelScroll { view: flick }   // browser-like wheel steps
    Flickable {
        id: flick
        acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
        anchors.fill: parent
        contentWidth: width
        contentHeight: layout.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        onContentYChanged: if (contentY + height > contentHeight - 800) root.page.videos.loadMore()

        GridLayout {
            id: layout
            x: 24
            y: 24
            width: flick.width - 48
            columns: root.wide ? 2 : 1
            columnSpacing: 24
            rowSpacing: 24

            // ---- the playlist's card
            Rectangle {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: root.wide ? 360 : -1
                Layout.fillWidth: !root.wide
                Layout.preferredHeight: card.implicitHeight + 48
                radius: 16
                color: "#3a3a46"
                visible: root.page.title.length > 0
                ColumnLayout {
                    id: card
                    x: 24; y: 24
                    width: parent.width - 48
                    spacing: 12
                    RoundedImage {
                        Layout.fillWidth: true
                        Layout.maximumWidth: 480
                        Layout.preferredHeight: width * 9 / 16
                        url: root.page.thumbnail
                        radius: 12
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.playAll() }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: root.page.title
                        color: "white"
                        font.pixelSize: 28
                        font.weight: Font.Bold
                        wrapMode: Text.Wrap
                    }
                    RowLayout {
                        spacing: 8
                        visible: root.page.owner.length > 0
                        RoundedImage {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            visible: root.page.avatar.length > 0
                            url: root.page.avatar
                            radius: 12
                        }
                        Label {
                            text: root.page.owner
                            color: "white"
                            font.underline: ownerLink.containsMouse
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            MouseArea {   // underlined on hover, like a link
                                id: ownerLink
                                anchors.fill: parent
                                hoverEnabled: enabled
                                enabled: root.page.ownerId.length > 0
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: root.openChannel(root.page.ownerId)
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: [root.page.videoCount, root.page.views, root.page.updated].filter(s => s.length > 0).join(" • ")
                        color: "#ccffffff"
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                    AbstractButton {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        hoverEnabled: true
                        onClicked: root.playAll()
                        background: Rectangle { radius: 18; color: parent.hovered ? "#e5e5e5" : "white" }
                        contentItem: Label {
                            text: "▶  " + qsTr("Play all")
                            color: "#0f0f0f"   // on the white button, in both themes
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    AbstractButton {   // download the whole playlist (ListDownloadMenu)
                        id: listDownload
                        focusPolicy: Qt.NoFocus
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        hoverEnabled: true
                        onClicked: listMenu.opened ? listMenu.close() : listMenu.open()
                        background: Rectangle { radius: 18; color: parent.hovered ? "#4dffffff" : "#33ffffff" }
                        contentItem: Row {
                            spacing: 8
                            leftPadding: (listDownload.width - implicitWidth) / 2
                            Glyph { anchors.verticalCenter: parent.verticalCenter; code: "\uE896"; color: "white"; font.pixelSize: 15 }
                            Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Download all"); color: "white"; font.pixelSize: 14; font.weight: Font.Medium }
                        }
                        ListDownloadMenu {
                            id: listMenu
                            list: root.page.videos
                            title: root.page.title
                            y: listDownload.height + 4
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: root.page.description
                        color: "#ccffffff"
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                }
            }

            // ---- the videos, numbered
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: root.page.videos
                    delegate: AbstractButton {
                        id: row
                        required property string videoId
                        required property string title
                        required property string channel
                        required property string channelId
                        required property string duration
                        required property string views
                        required property string published
                        required property string thumbnail
                        required property int playlistIndex
                        required property int index
                        Layout.fillWidth: true
                        Layout.preferredHeight: 106
                        hoverEnabled: true
                        onClicked: root.openIn(videoId, root.page.playlistId, playlistIndex >= 0 ? playlistIndex : index)
                        background: Rectangle { radius: 12; color: row.hovered ? Theme.tint : "transparent" }
                        contentItem: RowLayout {
                            spacing: 8
                            Label {
                                Layout.preferredWidth: 28
                                horizontalAlignment: Text.AlignHCenter
                                text: (row.playlistIndex >= 0 ? row.playlistIndex : row.index) + 1
                                color: Theme.secondary
                                font.pixelSize: 14
                            }
                            Thumbnail {
                                Layout.preferredWidth: 160
                                Layout.preferredHeight: 90
                                url: row.thumbnail
                                duration: row.duration
                                radius: 8
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.leftMargin: 8
                                spacing: 4
                                Label {
                                    Layout.fillWidth: true
                                    text: row.title
                                    color: Theme.text
                                    font.pixelSize: 16
                                    font.weight: Font.Medium
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                                RowLayout {   // the channel (underlined on hover, like a link), views, age
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Label {
                                        Layout.maximumWidth: parent.width
                                        text: row.channel
                                        visible: text.length > 0
                                        color: rowChannel.containsMouse ? Theme.text : Theme.secondary
                                        font.underline: rowChannel.containsMouse
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                        MouseArea {
                                            id: rowChannel
                                            anchors.fill: parent
                                            hoverEnabled: enabled
                                            enabled: row.channelId.length > 0
                                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                            onClicked: root.openChannel(row.channelId)
                                        }
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: (row.channel.length > 0 ? " • " : "") + [row.views, row.published].filter(s => s.length > 0).join(" • ")
                                        visible: row.views.length > 0 || row.published.length > 0
                                        color: Theme.secondary
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }
                                }
                            }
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
}
