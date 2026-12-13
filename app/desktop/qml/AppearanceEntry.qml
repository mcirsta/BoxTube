import QtQuick
import BoxTube

// "Appearance: Device ›" in the menus; it opens the Appearance page (AppearancePage.qml).
MenuEntry {
    glyph: ""
    label: qsTr("Appearance")
    value: Theme.mode === "dark" ? qsTr("Dark") : Theme.mode === "light" ? qsTr("Light") : qsTr("Device")
    chevron: true
}
