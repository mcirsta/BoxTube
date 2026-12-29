import QtQuick
import QtQuick.Controls
import BoxTubeNative

Window {
    id: win
    width: 1120; height: 760
    visible: true
    title: video.title || "BoxTube native player (prototype)"
    color: "transparent"   // the video's layer is under this window's own view
    function clock(s) { s = Math.max(0, Math.floor(s)); return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0") }
    readonly property bool full: visibility === Window.FullScreen

    Rectangle { anchors.fill: parent; color: "#181818" }

    NativeVideoItem {
        id: video
        objectName: "video"
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: win.full ? 0 : 16 }
        height: win.full ? parent.height : Math.min(width * 9 / 16, parent.height - 90)

        HoverHandler { id: hover; onPointChanged: rest.restart() }
        Timer { id: rest; interval: 2500 }
        TapHandler { onTapped: video.paused = !video.paused; onDoubleTapped: win.toggle() }

        Text { anchors.centerIn: parent; text: video.status; color: "white"; font.pixelSize: 17; width: parent.width - 80; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter }
        BusyIndicator { anchors.centerIn: parent; running: video.waiting && !video.status; palette.dark: "white" }

        Rectangle {   // the controls, half transparent over the video
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 }
            height: 62; radius: 12; color: "#99000000"
            opacity: video.paused || (hover.hovered && rest.running) || bar.pressed ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 150 } }
            Slider {
                id: bar
                anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 10; rightMargin: 10 }
                height: 24; from: 0; to: Math.max(1, video.duration)
                onPressedChanged: if (!pressed) video.seek(value)
                Binding on value { when: !bar.pressed; value: video.position }
            }
            Row {
                anchors { left: parent.left; bottom: parent.bottom; leftMargin: 14; bottomMargin: 6 }
                spacing: 14
                component Key: Text { color: "white"; font.pixelSize: 15; signal hit; TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: parent.hit() } }
                Key { text: video.paused ? "▶" : "❚❚"; width: 22; onHit: video.paused = !video.paused }
                Key { text: win.clock(bar.pressed ? bar.value : video.position) + " / " + win.clock(video.duration) }
                Key { text: video.muted ? "Sound off" : "Sound on"; onHit: video.muted = !video.muted }
                Key { text: video.rate + "×"; onHit: video.rate = video.rate >= 2 ? 0.5 : video.rate + 0.25 }
                Key { text: win.full ? "Leave full screen" : "Full screen"; onHit: win.toggle() }
            }
        }
    }
    Text {
        visible: !win.full
        anchors { left: parent.left; right: parent.right; top: video.bottom; margins: 16 }
        text: video.details; color: "#aaa"; font.pixelSize: 12; wrapMode: Text.Wrap
    }
    function toggle() { visibility = full ? Window.Windowed : Window.FullScreen }
    Shortcut { sequence: "Space"; onActivated: video.paused = !video.paused }
    Shortcut { sequence: "Left"; onActivated: video.seek(video.position - 5) }
    Shortcut { sequence: "Right"; onActivated: video.seek(video.position + 5) }
    Shortcut { sequence: "F"; onActivated: win.toggle() }
    Shortcut { sequence: "M"; onActivated: video.muted = !video.muted }
    Shortcut { sequence: "Escape"; enabled: win.full; onActivated: win.toggle() }
}
