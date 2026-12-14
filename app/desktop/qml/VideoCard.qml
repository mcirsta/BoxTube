import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Home page card: thumbnail, then avatar beside title, channel, views and age. A Mix (mix) has its picture on a stack.
AbstractButton {
    id: root
    required property string videoId
    required property string title
    required property string channel
    required property string channelId
    required property string avatar
    required property string duration
    required property string views
    required property string published
    required property string thumbnail
    required property int live
    required property bool members   // for the channel's paying members only
    property bool mix: false
    signal open(string videoId)
    signal openChannel(string channelId)
    onClicked: opener.click()
    NewTabOpener {
        id: opener
        title: root.title; channel: root.channel; hasChannel: root.channelId.length > 0
        onOpen: root.open(root.videoId)
        onOpenChannel: root.openChannel(root.channelId)
    }
    hoverEnabled: true

    contentItem: ColumnLayout {
        spacing: 12
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: width * 9 / 16
            Rectangle {   // a Mix: the stack behind the picture, showing above it
                visible: root.mix
                x: 12; y: -6
                width: parent.width - 24; height: 16
                radius: 8
                color: Theme.border
            }
            Thumbnail {
                anchors.fill: parent
                url: root.thumbnail
                duration: root.duration
                live: root.live
                radius: 12
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            RoundedImage {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                url: root.avatar
                radius: 18
                visible: root.avatar.length > 0
                MouseArea {   // the channel's page
                    anchors.fill: parent
                    enabled: root.channelId.length > 0
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: opener.clickChannel()
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    Layout.fillWidth: true
                    text: root.title
                    color: Theme.text
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    text: root.channel
                    visible: text.length > 0
                    color: channelLink.containsMouse ? Theme.text : Theme.secondary
                    font.underline: channelLink.containsMouse
                    font.pixelSize: 14
                    elide: Text.ElideRight
                    MouseArea {   // the channel's page; underlined on hover, like a link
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
                    text: [root.views, root.published].filter(s => s.length > 0).join(" • ")
                    visible: text.length > 0
                    color: Theme.secondary
                    font.pixelSize: 14
                    elide: Text.ElideRight
                }
                Rectangle {   // "Members only", as YouTube marks it
                    visible: root.members
                    Layout.preferredWidth: membersLabel.implicitWidth + 12
                    Layout.preferredHeight: membersLabel.implicitHeight + 4
                    radius: 4
                    color: Theme.tint
                    Label {
                        id: membersLabel
                        anchors.centerIn: parent
                        text: "\u2605 " + qsTr("Members only")
                        color: Theme.text
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
