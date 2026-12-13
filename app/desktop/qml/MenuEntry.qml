import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// One line of a popup menu: an icon (or the space for one) and its text, highlighted under the mouse.
AbstractButton {
    id: root
    property string glyph
    property string label
    implicitHeight: Math.max(40, text.implicitHeight + 16)
    hoverEnabled: true
    background: Rectangle { color: root.hovered ? Theme.hover : "transparent" }
    contentItem: Item {
        Glyph { id: icon; x: 16; width: 24; anchors.verticalCenter: parent.verticalCenter; code: root.glyph }
        Label {
            id: text
            anchors.left: icon.right; anchors.leftMargin: 16; anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            text: root.label; color: Theme.text; font.pixelSize: 14; wrapMode: Text.Wrap
        }
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
