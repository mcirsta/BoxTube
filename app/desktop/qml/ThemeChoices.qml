import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The appearance choices (device, dark, light), for the menus' Appearance page; the one in use has a check.
Column {
    id: root
    signal chosen()   // the menu closes
    Repeater {
        model: [{ mode: "system", label: qsTr("Use device theme"), glyph: "" }, { mode: "dark", label: qsTr("Dark theme"), glyph: "" },
                { mode: "light", label: qsTr("Light theme"), glyph: "" }]
        delegate: MenuEntry {
            required property var modelData
            width: root.width
            glyph: modelData.glyph
            label: modelData.label
            ticked: Theme.mode === modelData.mode
            onClicked: { Theme.setMode(modelData.mode); root.chosen() }
        }
    }
}
