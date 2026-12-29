import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// Share, opened from the control bar: copy the video's link, also from the current time.
Popup {
    id: root
    required property PlayerItem player
    property string copied: ""   // which link was just copied, for a moment
    function clock(s) { s = Math.floor(s); const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, x = s % 60
                        return (h ? h + ":" + String(m).padStart(2, "0") : m) + ":" + String(x).padStart(2, "0") }

    width: 340
    padding: 8
    onClosed: copied = ""
    background: Rectangle { radius: 12; color: "#e6202020" }
    Timer { id: copiedTimer; interval: 1500; onTriggered: root.copied = "" }

    component Line: AbstractButton {   // one line: label left, detail right
        id: line
        property string label
        property string detail
        property bool more: false
        width: parent ? parent.width : 0
        height: 40
        hoverEnabled: true
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        background: Rectangle { radius: 6; color: line.hovered && line.enabled ? "#33ffffff" : "transparent" }
        contentItem: Item {
            Label {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                text: line.label
                color: "white"
                font.pixelSize: 14
                elide: Text.ElideRight
                width: parent.width - detailLabel.width - 36
            }
            Label {
                id: detailLabel
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: line.detail + (line.more ? "  ›" : "")
                color: "#ccffffff"
                font.pixelSize: 13
            }
        }
    }

    contentItem: Column {
        Column {
            width: parent.width
            Line {
                label: root.copied === "link" ? qsTr("Link copied") : qsTr("Copy link")
                onClicked: { Downloads.copyLink(); root.copied = "link"; copiedTimer.restart() }
            }
            Line {
                visible: !root.player.live && root.player.position >= 1
                label: root.copied === "time" ? qsTr("Link copied") : qsTr("Copy link at %1").arg(root.clock(root.player.position))
                onClicked: { Downloads.copyLink(root.player.position); root.copied = "time"; copiedTimer.restart() }
            }
        }
    }
}
