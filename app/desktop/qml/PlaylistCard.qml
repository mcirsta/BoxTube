import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A playlist: its picture on a stack, with the number of videos; title, owner, "View full playlist".
// wide: a search result row (picture on the left).
AbstractButton {
    id: root
    required property string playlistId
    required property string title
    required property string channel
    required property string channelId
    required property string views       // "17 videos"
    required property string published   // "View full playlist", "Updated today"
    required property string thumbnail
    property bool wide: false
    signal openPlaylist(string playlistId)
    signal openChannel(string channelId)
    onClicked: opener.click()
    NewTabOpener {
        id: opener
        title: root.title; channel: root.channel; hasChannel: root.channelId.length > 0
        onOpen: root.openPlaylist(root.playlistId)
        onOpenChannel: root.openChannel(root.channelId)
    }
    hoverEnabled: true
    implicitHeight: layout.implicitHeight

    contentItem: GridLayout {
        id: layout
        columns: root.wide ? 2 : 1
        columnSpacing: 16
        rowSpacing: 12
        Item {
            id: picture
            Layout.alignment: Qt.AlignTop
            Layout.fillWidth: !root.wide
            Layout.preferredWidth: root.wide ? Math.min(500, Math.max(240, root.width * 0.4)) : -1
            Layout.preferredHeight: (root.wide ? Layout.preferredWidth : width) * 9 / 16 + 8
            Rectangle {   // the stack behind the picture
                x: 12
                width: parent.width - 24
                height: 16
                radius: 8
                color: Theme.border
            }
            RoundedImage {
                y: 6
                width: parent.width
                height: parent.height - 6
                url: root.thumbnail
                radius: 12
                Label {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    leftPadding: 4; rightPadding: 4; topPadding: 1; bottomPadding: 1
                    text: "≡  " + root.views
                    color: "white"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    background: Rectangle { radius: 4; color: "#99000000" }
                }
            }
        }
        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            Layout.fillWidth: true
            spacing: 4
            Label {
                Layout.fillWidth: true
                text: root.title
                color: Theme.text
                font.pixelSize: root.wide ? 18 : 16
                font.weight: Font.Medium
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.channel
                color: channelLink.containsMouse ? Theme.text : Theme.secondary
                font.underline: channelLink.containsMouse
                font.pixelSize: 14
                elide: Text.ElideRight
                MouseArea {   // the owner's channel; underlined on hover, like a link
                    id: channelLink
                    anchors.fill: parent
                    hoverEnabled: enabled
                    enabled: root.channelId.length > 0
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: opener.clickChannel()
                }
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.published
                color: Theme.secondary
                font.pixelSize: 14
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
        }
        Item { Layout.fillHeight: true; visible: !root.wide }
    }
}
