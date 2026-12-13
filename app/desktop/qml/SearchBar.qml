import QtQuick
import QtQuick.Controls.Basic

// The pill-shaped search box with its button, as in youtube.com's top bar.
Item {
    id: root
    property alias text: field.text
    signal submitted(string text)
    implicitHeight: 40

    Row {
        anchors.fill: parent
        TextField {
            id: field
            width: parent.width - button.width
            height: parent.height
            leftPadding: 16
            placeholderText: qsTr("Search or paste a YouTube link")
            font.pixelSize: 16
            color: Theme.text
            selectByMouse: true
            onAccepted: root.submitted(text)
            // left half of a pill: a rounded box cut off on the right where the button joins
            background: Item {
                clip: true
                Rectangle {
                    width: parent.width + height
                    height: parent.height
                    radius: height / 2
                    color: Theme.background
                    border.color: field.activeFocus ? Theme.focus : Theme.border
                }
            }
        }
        AbstractButton {
            id: button
            width: 64
            height: parent.height
            onClicked: root.submitted(field.text)
            background: Item {   // right half of the pill
                clip: true
                Rectangle {
                    x: -height
                    width: parent.width + height
                    height: parent.height
                    radius: height / 2
                    color: button.pressed ? Theme.hover : Theme.searchButton
                    border.color: Theme.border
                }
                Rectangle { width: 1; height: parent.height; color: Theme.border }
            }
            contentItem: Item {
                // magnifier
                Rectangle {
                    x: parent.width / 2 - 9; y: parent.height / 2 - 9
                    width: 13; height: 13; radius: 6.5
                    color: "transparent"; border.color: Theme.text; border.width: 2
                }
                Rectangle {
                    x: parent.width / 2 + 1; y: parent.height / 2 + 4
                    width: 8; height: 2; radius: 1
                    color: Theme.text
                    rotation: 45
                    transformOrigin: Item.Left
                }
            }
        }
    }
}
