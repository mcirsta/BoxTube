import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import BoxTube

// A comment of the watch page with its replies, opened in place ("184 replies", then "Show more replies").
ColumnLayout {
    id: root
    required property CommentList source
    required property int index
    required property string author
    required property string channelId
    required property string avatar
    required property string published
    required property string likes
    required property string replyCount
    required property string text
    required property bool creator
    required property bool verified
    required property bool hearted
    required property bool pinned
    signal openChannel(string channelId)
    property bool open: false
    spacing: 8

    CommentBody {
        Layout.fillWidth: true
        author: root.author; channelId: root.channelId; avatar: root.avatar; published: root.published; likes: root.likes
        text: root.text; creator: root.creator; verified: root.verified; hearted: root.hearted; pinned: root.pinned
        onOpenChannel: id => root.openChannel(id)
    }
    AbstractButton {
        Layout.leftMargin: 48
        visible: root.replyCount.length > 0
        hoverEnabled: true
        onClicked: {
            root.open = !root.open
            if (root.open && !replies.loaded) replies.loadReplies(root.source, root.index)
        }
        background: Rectangle { radius: 18; color: parent.hovered ? Theme.linkHover : "transparent" }
        leftPadding: 12; rightPadding: 12; topPadding: 8; bottomPadding: 8
        contentItem: Label {
            text: (root.open ? "▴ " : "▾ ") + root.replyCount + (root.replyCount === "1" ? qsTr(" reply") : qsTr(" replies"))
            color: Theme.link
            font.pixelSize: 14
            font.weight: Font.Medium
        }
    }
    CommentList { id: replies }
    ColumnLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 56
        visible: root.open
        spacing: 12
        Repeater {
            model: root.open ? replies : null
            delegate: CommentBody {
                required author
                required channelId
                required avatar
                required published
                required likes
                required text
                required creator
                required verified
                required hearted
                Layout.fillWidth: true
                reply: true
                onOpenChannel: id => root.openChannel(id)
            }
        }
        BusyIndicator { running: replies.busy; visible: running; Layout.preferredHeight: 32; Layout.preferredWidth: 32 }
        AbstractButton {
            visible: replies.hasMore && !replies.busy
            hoverEnabled: true
            onClicked: replies.loadMore()
            background: Rectangle { radius: 18; color: parent.hovered ? Theme.linkHover : "transparent" }
            leftPadding: 12; rightPadding: 12; topPadding: 8; bottomPadding: 8
            contentItem: Label {
                text: "↳ " + qsTr("Show more replies")
                color: Theme.link
                font.pixelSize: 14
                font.weight: Font.Medium
            }
        }
    }
}
