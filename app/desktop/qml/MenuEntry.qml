import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// One line of a popup menu: an icon, its text, highlighted under the mouse. At the right, as the entry needs: the
// current value with a chevron (it opens a page of choices), a check (the choice in use), or a switch (on/off).
AbstractButton {
    id: root
    property string glyph
    property string label
    property string detail         // a second, smaller line under the text (a folder): shortened in the middle
    property string value          // dim, before the chevron
    property bool chevron: false
    property bool ticked: false
    property int toggle: -1        // -1 none, 0 off, 1 on
    property color swatch: "transparent"   // a coloured dot in place of the icon (SponsorBlock's categories)
    implicitHeight: Math.max(40, lines.implicitHeight + 16)
    hoverEnabled: true
    background: Rectangle { color: root.hovered ? Theme.hover : "transparent" }
    contentItem: Item {
        Glyph { id: icon; x: 16; width: 24; anchors.verticalCenter: parent.verticalCenter; code: root.glyph }
        Rectangle { visible: root.swatch.a > 0; x: 21; width: 14; height: 14; radius: 7; color: root.swatch; anchors.verticalCenter: parent.verticalCenter }
        Column {
            id: lines
            anchors.left: icon.right; anchors.leftMargin: 16; anchors.right: trail.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Label { width: parent.width; text: root.label; color: Theme.text; font.pixelSize: 14; wrapMode: Text.Wrap }
            Label { width: parent.width; visible: root.detail.length > 0; text: root.detail; color: Theme.secondary; font.pixelSize: 12; elide: Text.ElideMiddle }
        }
        Row {
            id: trail
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Label { visible: root.value.length > 0; text: root.value; color: Theme.secondary; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
            Glyph { visible: root.chevron; code: ""; font.pixelSize: 12; color: Theme.secondary; anchors.verticalCenter: parent.verticalCenter }
            Glyph { visible: root.ticked; code: ""; font.pixelSize: 16; anchors.verticalCenter: parent.verticalCenter }
            Rectangle {   // the switch
                visible: root.toggle >= 0
                anchors.verticalCenter: parent.verticalCenter
                width: 34; height: 18; radius: 9
                color: root.toggle === 1 ? Theme.link : Theme.border
                Rectangle { x: root.toggle === 1 ? parent.width - width - 2 : 2; y: 2; width: 14; height: 14; radius: 7; color: "white" }
            }
        }
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
