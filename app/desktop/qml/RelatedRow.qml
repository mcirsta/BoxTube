import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Related video beside the player: small thumbnail; title, channel, views and age.
AbstractButton {
    id: root
    required property string videoId
    required property string title
    required property string channel
    required property string duration
    required property string views
    required property string published
    required property string thumbnail
    required property int live
    signal open(string videoId)
    onClicked: opener.click()
    NewTabOpener { id: opener; title: root.title; onOpen: root.open(root.videoId) }
    implicitHeight: 94

    contentItem: RowLayout {
        spacing: 8
        Thumbnail {
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 168
            Layout.preferredHeight: 94
            url: root.thumbnail
            duration: root.duration
            live: root.live
            radius: 8
        }
        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            Layout.fillWidth: true
            spacing: 4
            Label {
                Layout.fillWidth: true
                text: root.title
                color: Theme.text
                font.pixelSize: 14
                font.weight: Font.Medium
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                text: root.channel
                color: Theme.secondary
                font.pixelSize: 12
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                text: [root.views, root.published].filter(s => s.length > 0).join(" • ")
                color: Theme.secondary
                font.pixelSize: 12
                elide: Text.ElideRight
            }
        }
    }
}
