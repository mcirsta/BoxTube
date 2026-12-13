import QtQuick
import QtQuick.Controls.Basic
import QtCore
import BoxTube

// The audio-only setting, for the menus: every video starts as audio only (the best audio over its picture), as
// when Audio only is picked in the player's Quality menu. A quality picked there still brings the video back for
// that video. Read when a video starts.
MenuEntry {
    id: root
    signal chosen()   // the menu closes
    Settings { id: store; category: "playback"; property bool audioOnly: false }
    glyph: "\uE7F6"
    toggle: store.audioOnly ? 1 : 0
    label: qsTr("Audio only for every video")
    onClicked: { store.audioOnly = !store.audioOnly; store.sync(); root.chosen() }
}
