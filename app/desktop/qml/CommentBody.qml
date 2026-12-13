import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// One comment: avatar; author and age, the text (four lines, the rest on "Read more"), likes and the creator's heart.
RowLayout {
    id: root
    property string author
    property string channelId
    property string avatar
    property string published
    property string likes
    property string text
    property bool creator
    property bool verified
    property bool hearted
    property bool pinned
    property bool reply
    signal openChannel(string channelId)
    spacing: 16

    RoundedImage {
        Layout.alignment: Qt.AlignTop
        Layout.preferredWidth: root.reply ? 24 : 40
        Layout.preferredHeight: Layout.preferredWidth
        url: root.avatar
        radius: width / 2
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.openChannel(root.channelId) }
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4
        Label {
            visible: root.pinned
            text: "📌 " + qsTr("Pinned")
            color: Theme.secondary
            font.pixelSize: 12
        }
        RowLayout {
            spacing: 6
            Label {   // the creator's own comments carry their name on a grey pill
                text: root.author + (root.verified ? " ✓" : "")
                color: root.creator ? "white" : Theme.text
                font.pixelSize: 13
                font.weight: Font.Medium
                leftPadding: root.creator ? 6 : 0
                rightPadding: root.creator ? 6 : 0
                background: Rectangle { visible: root.creator; radius: 10; color: "#888888" }
                font.underline: authorLink.containsMouse   // like a link
                MouseArea { id: authorLink; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.openChannel(root.channelId) }
            }
            Label {
                text: root.published
                color: Theme.secondary
                font.pixelSize: 12
            }
        }
        Label {
            id: body
            property bool open: false
            Layout.fillWidth: true
            text: root.text
            color: Theme.text
            font.pixelSize: 14
            wrapMode: Text.Wrap
            maximumLineCount: open ? 100000 : 4
            elide: Text.ElideRight
        }
        Label {
            visible: body.truncated || body.open
            text: body.open ? qsTr("Show less") : qsTr("Read more")
            color: Theme.secondary
            font.pixelSize: 14
            font.weight: Font.Medium
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: body.open = !body.open }
        }
        RowLayout {
            spacing: 12
            Label {
                text: "👍 " + root.likes
                color: Theme.secondary
                font.pixelSize: 12
            }
            Label {
                visible: root.hearted
                text: "❤"
                color: "#ff0033"
                font.pixelSize: 12
            }
        }
    }
}
