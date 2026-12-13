import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The download setting, for the menus: save each file automatically into Downloads\BoxTube instead of being asked.
MenuEntry {
    id: root
    signal chosen()   // the menu closes
    glyph: Downloads.autoSave ? "\uE73E" : ""
    label: qsTr("Save automatically to %1").arg(Downloads.autoFolder)
    onClicked: { Downloads.autoSave = !Downloads.autoSave; root.chosen() }
}
