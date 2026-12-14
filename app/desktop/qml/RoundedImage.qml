import QtQuick

// A picture from the core with rounded corners (thumbnails, avatars). The corners are cut when the picture is decoded
// (ThumbnailProvider, "r<radius>/", in thousandths of the width), at the size it is shown, so this is one plain image.
Item {
    id: root
    property string url
    property real radius: 12
    property color placeholder: Theme.tint

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.placeholder
        visible: img.status !== Image.Ready
    }
    Image {
        id: img
        anchors.fill: parent
        source: root.url && root.width > 0 && root.height > 0
                ? "image://bt/r" + Math.round(1000 * root.radius / root.width) + "/" + encodeURIComponent(root.url) : ""
        sourceSize: Qt.size(Math.ceil(root.width), Math.ceil(root.height))   // Qt asks for it in device pixels
        asynchronous: true
    }
}
