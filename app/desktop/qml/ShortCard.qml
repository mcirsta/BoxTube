import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A Short in a shelf or grid: tall picture, title and views below it.
AbstractButton {
    id: root
    required property string videoId
    required property string title
    required property string views
    required property string thumbnail
    signal open(string videoId)
    onClicked: opener.click()
    NewTabOpener { id: opener; title: root.title; onOpen: root.open(root.videoId) }
    hoverEnabled: true

    contentItem: ColumnLayout {
        spacing: 8
        RoundedImage {
            Layout.fillWidth: true
            Layout.preferredHeight: width * 16 / 9
            url: root.thumbnail
            radius: 12
        }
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
            text: root.views
            color: Theme.secondary
            font.pixelSize: 14
            elide: Text.ElideRight
        }
        Item { Layout.fillHeight: true }
    }
}
