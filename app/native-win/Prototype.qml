import QtQuick
import BoxTubeNative

// The test window: a page that scrolls, the video in it, and controls over the video; F for full screen.
Window {
    id: window
    width: 1400; height: 900; visible: true; color: "white"
    property bool full: false
    property bool controls: true
    visibility: full ? Window.FullScreen : Window.Windowed
    Flickable {
        id: page
        objectName: "page"
        anchors.fill: parent; contentHeight: 2400; interactive: !window.full
        VideoItem {
            id: video
            objectName: "video"
            x: window.full ? 0 : 24; y: window.full ? page.contentY : 80
            width: window.full ? window.width : window.width - 48; height: window.full ? window.height : width * 9 / 16
            Rectangle {
                visible: window.controls
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 56; color: "#90000000"
                Text { anchors.centerIn: parent; color: "white"; font.pixelSize: 16; text: video.line }
            }
            MouseArea { anchors.fill: parent; onClicked: video.toggle(); onDoubleClicked: window.full = !window.full }
        }
        Text { visible: !window.full; x: 24; y: 900; font.pixelSize: 24; text: "The page below the video" }
    }
    Item { focus: true; Keys.onPressed: (e) => {
        if (e.key === Qt.Key_F) window.full = !window.full
        else if (e.key === Qt.Key_C) window.controls = !window.controls
        else if (e.key === Qt.Key_Space) video.toggle()
        else if (e.key === Qt.Key_Left) video.skip(-5)
        else if (e.key === Qt.Key_Right) video.skip(5)
    } }
}
