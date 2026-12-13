import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The download setting, for the menus: save each file automatically into Downloads\BoxTube instead of being asked.
MenuEntry {
    id: root
    signal chosen()   // the menu closes
    glyph: "\uE896"
    toggle: Downloads.autoSave ? 1 : 0
    label: qsTr("Save downloads automatically")
    detail: Downloads.autoFolder
    onClicked: { Downloads.autoSave = !Downloads.autoSave; root.chosen() }
}
