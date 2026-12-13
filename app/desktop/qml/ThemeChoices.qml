import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The appearance choices (device, dark, light), for the menus.
Column {
    id: root
    signal chosen()   // the menu closes
    Repeater {
        model: [{ mode: "system", label: qsTr("Use device theme") }, { mode: "dark", label: qsTr("Dark theme") },
                { mode: "light", label: qsTr("Light theme") }]
        delegate: MenuEntry {
            required property var modelData
            width: root.width
            glyph: Theme.mode === modelData.mode ? "" : ""
            label: modelData.label
            onClicked: { Theme.setMode(modelData.mode); root.chosen() }
        }
    }
}
