import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import BoxTube

// Shorts, one at a time as on youtube.com: the tall video in the middle, looping, with its title and channel over the
// bottom of the picture; the wheel, the arrow keys or the buttons at the right go to the previous or next Short of the
// shelf it was opened from.
Item {
    id: root
    property var ids: []
    property int at: 0
    property alias player: player
    signal openChannel(string channelId)

    function start(list, index) {
        ids = list
        at = Math.max(0, Math.min(index, list.length - 1))
        play()
    }
    function play() {
        if (at < 0 || at >= ids.length) return
        player.loop = true
        player.open(ids[at])
        info.load(ids[at])
    }
    function step(d) {
        const n = at + d
        if (n < 0 || n >= ids.length) return
        at = n
        play()
    }
    function stop() { player.stop(); info.clear() }

    WatchPage { id: info }   // title, channel and likes of the Short being played

    focus: visible
    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)
    Keys.onSpacePressed: player.togglePause()

    WheelHandler {   // one Short per notch
        property real sum: 0
        onWheel: event => {
            sum += event.angleDelta.y
            if (Math.abs(sum) >= 120) { root.step(sum > 0 ? -1 : 1); sum = 0 }
        }
    }

    Rectangle {
        id: frame
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 16
        anchors.bottomMargin: 16
        width: height * 9 / 16
        radius: 12
        color: "black"
        clip: true

        PlayerItem {
            id: player
            anchors.fill: parent
        }
        BusyIndicator {
            anchors.centerIn: parent
            running: player.busy
        }
        Label {
            anchors.centerIn: parent
            visible: !player.busy && text.length > 0 && text !== qsTr("Loading")
            text: player.status
            color: "white"
            font.pixelSize: 16
            wrapMode: Text.Wrap
            width: Math.min(implicitWidth, parent.width - 40)
            horizontalAlignment: Text.AlignHCenter
        }
        MouseArea {
            anchors.fill: parent
            onClicked: player.togglePause()
        }
        Label {   // paused: a play sign in the middle
            anchors.centerIn: parent
            visible: player.paused && !player.busy
            text: "▶"
            color: "#ddffffff"
            font.pixelSize: 64
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: details.implicitHeight + 48
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#00000000" }
                GradientStop { position: 1.0; color: "#b0000000" }
            }
        }
        ColumnLayout {
            id: details
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: progress.top
            anchors.margins: 16
            spacing: 8
            RowLayout {
                spacing: 8
                visible: info.channel.length > 0
                RoundedImage {
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    url: info.avatar
                    radius: 16
                }
                Label {
                    text: info.channel
                    color: "white"
                    font.underline: shortChannel.containsMouse
                    font.pixelSize: 14
                    font.weight: Font.Medium
                    MouseArea { id: shortChannel; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.openChannel(info.channelId) }
                }
            }
            Label {
                Layout.fillWidth: true
                text: info.title || player.title
                color: "white"
                font.pixelSize: 14
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
        Rectangle {   // progress along the bottom edge
            id: progress
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            height: 3
            width: player.duration > 0 ? parent.width * player.position / player.duration : 0
            color: Theme.progress
        }
    }

    // likes, then previous and next
    ColumnLayout {
        anchors.left: frame.right
        anchors.leftMargin: 16
        anchors.bottom: frame.bottom
        spacing: 16
        Label {
            Layout.alignment: Qt.AlignHCenter
            visible: info.likes.length > 0
            text: "👍\n" + info.likes
            horizontalAlignment: Text.AlignHCenter
            color: Theme.text
            font.pixelSize: 13
        }
        Repeater {
            model: [{ sign: "▲", d: -1 }, { sign: "▼", d: 1 }]
            delegate: AbstractButton {
                required property var modelData
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48
                enabled: root.at + modelData.d >= 0 && root.at + modelData.d < root.ids.length
                hoverEnabled: true
                onClicked: root.step(modelData.d)
                HoverHandler { enabled: parent.enabled; cursorShape: Qt.PointingHandCursor }
                background: Rectangle { radius: 24; color: parent.hovered ? Theme.hover : Theme.tint; opacity: parent.enabled ? 1 : 0.4 }
                contentItem: Label {
                    text: modelData.sign
                    color: Theme.text
                    font.pixelSize: 18
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
