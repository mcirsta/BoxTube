import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import BoxTube

ApplicationWindow {
    id: window
    property string initialLink
    width: 1280
    height: 800
    visible: true
    title: player.title ? player.title + " - BoxTube" : "BoxTube"

    function clock(s) {
        s = Math.max(0, Math.floor(s))
        const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, sec = s % 60
        const mm = h > 0 && m < 10 ? "0" + m : "" + m
        return (h > 0 ? h + ":" : "") + mm + ":" + (sec < 10 ? "0" + sec : sec)
    }

    Component.onCompleted: if (initialLink) player.open(initialLink)

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            TextField {
                id: link
                Layout.fillWidth: true
                placeholderText: qsTr("YouTube link or video id")
                text: window.initialLink
                selectByMouse: true
                onAccepted: player.open(text)
            }
            Button {
                text: qsTr("Open")
                enabled: link.text.length > 0
                onClicked: player.open(link.text)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "black"
            MpvItem {
                id: player
                anchors.fill: parent
            }
            Label {
                anchors.centerIn: parent
                visible: text.length > 0
                text: player.status
                color: "white"
                font.pixelSize: 18
                wrapMode: Text.Wrap
                width: Math.min(implicitWidth, parent.width - 40)
                horizontalAlignment: Text.AlignHCenter
            }
            MouseArea {
                anchors.fill: parent
                onClicked: player.togglePause()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            spacing: 8
            Button {
                text: player.paused ? qsTr("Play") : qsTr("Pause")
                onClicked: player.togglePause()
            }
            Label { text: window.clock(player.position) }
            Slider {
                id: timeline
                Layout.fillWidth: true
                from: 0
                to: Math.max(player.duration, 1)
                value: pressed ? value : player.position
                onPressedChanged: if (!pressed) player.seek(value)
            }
            Label { text: window.clock(player.duration) }
            Label { text: player.streamInfo; opacity: 0.6 }
            Slider {
                Layout.preferredWidth: 110
                from: 0
                to: 100
                value: player.volume
                onMoved: player.volume = value
            }
        }
    }
}
