import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Search result: large thumbnail on the left; title, views and age, channel, description excerpt on the right.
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
    required property string snippet
    required property int live
    signal open(string videoId)
    signal openChannel(string channelId)
    onClicked: opener.click()
    NewTabOpener {
        id: opener
        title: root.title; channel: root.channel; hasChannel: root.channelId.length > 0
        onOpen: root.open(root.videoId)
        onOpenChannel: root.openChannel(root.channelId)
    }
    implicitHeight: row.implicitHeight

    contentItem: RowLayout {
        id: row
        spacing: 16
        Thumbnail {
            id: thumb
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: Math.min(500, Math.max(240, root.width * 0.4))
            Layout.preferredHeight: Layout.preferredWidth * 9 / 16
            url: root.thumbnail
            duration: root.duration
            live: root.live
            radius: 12
        }
        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            Layout.fillWidth: true
            spacing: 6
            Label {
                Layout.fillWidth: true
                text: root.title
                color: Theme.text
                font.pixelSize: 18
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                text: [root.views, root.published].filter(s => s.length > 0).join(" • ")
                color: Theme.secondary
                font.pixelSize: 12
            }
            RowLayout {
                id: channelRow
                Layout.topMargin: 6
                Layout.bottomMargin: 6
                spacing: 8
                RoundedImage {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    url: root.avatar
                    radius: 12
                    visible: root.avatar.length > 0
                }
                Label {
                    text: root.channel
                    color: channelHover.hovered ? Theme.text : Theme.secondary
                    font.underline: channelHover.hovered
                    font.pixelSize: 12
                }
                // avatar and name: the channel's page; the name underlined on hover, like a link
                TapHandler { enabled: root.channelId.length > 0; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: opener.clickChannel() }
                HoverHandler { id: channelHover; enabled: root.channelId.length > 0; cursorShape: Qt.PointingHandCursor }
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.snippet
                color: Theme.secondary
                font.pixelSize: 12
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
    }
}
