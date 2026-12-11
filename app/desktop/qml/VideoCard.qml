import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Home page card: thumbnail, then avatar beside title, channel, views and age.
AbstractButton {
    id: root
    required property string videoId
    required property string title
    required property string channel
    required property string avatar
    required property string duration
    required property string views
    required property string published
    required property string thumbnail
    required property int live
    signal open(string videoId)
    onClicked: open(videoId)
    hoverEnabled: true

    contentItem: ColumnLayout {
        spacing: 12
        Thumbnail {
            Layout.fillWidth: true
            Layout.preferredHeight: width * 9 / 16
            url: root.thumbnail
            duration: root.duration
            live: root.live
            radius: 12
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
                    color: Theme.secondary
                    font.pixelSize: 14
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    text: [root.views, root.published].filter(s => s.length > 0).join(" • ")
                    color: Theme.secondary
                    font.pixelSize: 14
                    elide: Text.ElideRight
                }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
