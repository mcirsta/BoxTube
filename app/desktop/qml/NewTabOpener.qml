import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// What every card shares for opening in a new tab, as in a browser: a middle-click or Ctrl+click opens the card's
// page in a tab behind the current one, and a right-click offers the same from a menu, with the card's channel.
// It also gives the card a link's pointer.
// The card calls click() for its own click and clickChannel() for its channel name; the opener answers with open()
// or openChannel(), and the page that opens (BrowserTab.qml) asks Links whether a new tab was wanted.
Item {
    id: root
    anchors.fill: parent
    property string title            // the new tab's name until it loads
    property string channel
    property bool hasChannel: false
    signal open()
    signal openChannel()

    function click() { go(Links.ctrlHeld(), false) }
    function clickChannel() { go(Links.ctrlHeld(), true) }
    function go(newTab, toChannel) {
        if (newTab) Links.askNewTab(toChannel ? channel : title)
        if (toChannel) openChannel(); else open()
        Links.takeNewTab()   // not taken (a page that has no tab form): the next click is an ordinary one
    }

    // A card is a link: the hand, as on the web. An area that takes no button, only for its pointer (a HoverHandler's
    // pointer did not show here).
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.PointingHandCursor }
    TapHandler { acceptedButtons: Qt.MiddleButton; onTapped: root.go(true, false) }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: point => {   // at the pointer, kept inside the window
            const at = root.mapToItem(menu.parent, point.position)
            menu.x = Math.max(8, Math.min(at.x, menu.parent.width - menu.width - 8))
            menu.y = Math.max(8, Math.min(at.y, menu.parent.height - menu.implicitHeight - 8))
            menu.open()
        }
    }
    Popup {
        id: menu
        parent: Overlay.overlay
        width: 260
        padding: 0
        topPadding: 6; bottomPadding: 6
        background: Rectangle { radius: 12; color: Theme.surface; border.color: Theme.border }
        contentItem: Column {
            MenuEntry {
                width: parent.width
                glyph: ""
                label: qsTr("Open in new tab")
                onClicked: { menu.close(); root.go(true, false) }
            }
            MenuEntry {
                width: parent.width
                visible: root.hasChannel
                glyph: ""
                label: qsTr("Open channel in new tab")
                onClicked: { menu.close(); root.go(true, true) }
            }
        }
    }
}
