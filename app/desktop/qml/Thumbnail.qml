import QtQuick
import QtQuick.Controls.Basic

// Video thumbnail with the duration (or LIVE / Upcoming) badge in the corner.
RoundedImage {
    id: root
    property string duration
    property int live: 0

    Label {
        visible: text.length > 0
        text: root.live === 1 ? qsTr("LIVE") : root.live === 2 ? qsTr("Upcoming") : root.duration
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 6
        leftPadding: 4; rightPadding: 4; topPadding: 1; bottomPadding: 1
        color: "white"
        font.pixelSize: 12
        font.weight: Font.Medium
        background: Rectangle { radius: 4; color: root.live === 1 ? "#cc0000" : "#99000000" }
    }
}
