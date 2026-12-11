import QtQuick
import QtQuick.Effects

// A picture from the core with rounded corners (thumbnails, avatars).
Item {
    id: root
    property string url
    property real radius: 12
    property color placeholder: Theme.tint

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.placeholder
    }
    Image {
        id: img
        anchors.fill: parent
        source: Theme.picture(root.url)
        sourceSize.width: Math.ceil(root.width * Screen.devicePixelRatio)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        visible: false
    }
    MultiEffect {
        anchors.fill: parent
        source: img
        visible: img.status === Image.Ready
        maskEnabled: true
        maskSource: mask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1.0
    }
    Item {
        id: mask
        anchors.fill: parent
        layer.enabled: true
        visible: false
        Rectangle {
            anchors.fill: parent
            radius: root.radius
        }
    }
}
