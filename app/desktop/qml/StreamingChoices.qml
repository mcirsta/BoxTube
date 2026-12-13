import QtQuick
import QtQuick.Controls.Basic
import QtCore
import BoxTube

// The streaming setting, for the menus: play every video over SABR, YouTube's streaming protocol, even when its
// formats have plain addresses (to try it; without addresses SABR is used anyway). Read when a video starts.
MenuEntry {
    id: root
    signal chosen()   // the menu closes
    Settings { id: store; category: "playback"; property bool sabr: false }
    glyph: "\uE93E"
    toggle: store.sabr ? 1 : 0
    label: qsTr("Always stream over SABR")
    onClicked: { store.sabr = !store.sabr; store.sync(); root.chosen() }
}
