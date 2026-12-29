import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The tabs, as in a browser: each with its picture or page icon, its title and ×, sharing the width evenly (240 px at
// most, down to the icon and ×), and + after the last. A middle-click closes a tab.
// Where the window has no system title bar (WindowFrame, Windows), the strip is the title bar: its empty part drags
// the window, and it draws the minimise, maximise and close buttons, in the system's style.
Rectangle {
    id: root
    property var tabs: []
    property int current: 0
    signal activated(int index)
    signal closed(int index)
    signal added()
    height: 40
    color: Theme.tint
    readonly property var win: Window.window
    readonly property bool maximized: win ? win.visibility === Window.Maximized : false
    // room kept at the right: the window's buttons and a stretch to drag the window by
    readonly property real reserved: WindowFrame.active ? windowButtons.width + 48 : 0
    readonly property real tabWidth: Math.max(56, Math.min(240, (width - 16 - 44 - reserved) / Math.max(1, tabs.length)))
    Binding { target: WindowFrame; property: "captionHeight"; value: root.height }
    Binding { target: WindowFrame; property: "captionLeft"; value: tabRow.x + tabRow.width }
    Binding { target: WindowFrame; property: "captionRight"; value: root.width - windowButtons.width }

    Rectangle {   // the window's top edge, which the system's title bar used to draw
        visible: WindowFrame.active && !root.maximized
        width: parent.width; height: 1
        color: Theme.border
    }
    Row {
        id: windowButtons
        visible: WindowFrame.active
        anchors.right: parent.right
        height: parent.height
        component FrameButton: AbstractButton {
            id: fb
            property string code
            property bool closes: false
            width: 46; height: parent.height
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            background: Rectangle { color: fb.hovered ? (fb.closes ? "#e81123" : Theme.hover) : "transparent" }
            contentItem: Glyph {
                code: fb.code
                font.pixelSize: 10
                color: fb.closes && fb.hovered ? "#ffffff" : Theme.text
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            }
        }
        FrameButton { code: "\uE921"; onClicked: root.win.showMinimized() }
        FrameButton { code: root.maximized ? "\uE923" : "\uE922"; onClicked: root.maximized ? root.win.showNormal() : root.win.showMaximized() }
        FrameButton { code: "\uE8BB"; closes: true; onClicked: root.win.close() }
    }

    Row {
        id: tabRow
        x: 8
        anchors.bottom: parent.bottom
        Repeater {
            model: root.tabs
            delegate: AbstractButton {
                id: tabButton
                required property var modelData
                required property int index
                readonly property bool selected: index === root.current
                width: root.tabWidth
                height: 34
                hoverEnabled: true
                onClicked: root.activated(index)
                ToolTip.visible: hovered && modelData.title.length > 0
                ToolTip.delay: 600
                ToolTip.text: modelData.title
                TapHandler { acceptedButtons: Qt.MiddleButton; onTapped: root.closed(tabButton.index) }
                background: Rectangle {
                    radius: 8
                    color: tabButton.selected ? Theme.background : tabButton.hovered ? Theme.hover : "transparent"
                    Rectangle {   // squares the bottom corners: the tab shown joins the toolbar below
                        visible: tabButton.selected
                        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                        height: parent.radius
                        color: parent.color
                    }
                }
                contentItem: Item {
                    RoundedImage {
                        id: picture
                        x: 4; width: 16; height: 16
                        anchors.verticalCenter: parent.verticalCenter
                        visible: tabButton.modelData.icon.length > 0
                        url: tabButton.modelData.icon
                        radius: 4
                    }
                    Glyph {
                        x: 4; width: 16
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !picture.visible
                        code: tabButton.modelData.glyph
                        font.pixelSize: 14
                    }
                    Label {
                        anchors.left: picture.right; anchors.leftMargin: 8
                        anchors.right: close.visible ? close.left : parent.right; anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        visible: width > 12
                        text: tabButton.modelData.title
                        color: Theme.text
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                    AbstractButton {
                        id: close
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: 20; height: 20
                        visible: tabButton.selected || tabButton.hovered
                        hoverEnabled: true
                        onClicked: root.closed(tabButton.index)
                        background: Rectangle { radius: 10; color: close.hovered ? Theme.hover : "transparent" }
                        contentItem: Glyph { code: ""; font.pixelSize: 10; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    }
                }
            }
        }
        AbstractButton {   // a new tab
            id: plus
            width: 36; height: 34
            hoverEnabled: true
            onClicked: root.added()
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: Qt.platform.os === "osx" ? qsTr("New tab (⌘T)") : qsTr("New tab (Ctrl+T)")
            background: Item {
                Rectangle { anchors.centerIn: parent; width: 28; height: 28; radius: 14; color: plus.hovered ? Theme.hover : "transparent" }
            }
            contentItem: Glyph { code: ""; font.pixelSize: 14; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        }
    }
}
