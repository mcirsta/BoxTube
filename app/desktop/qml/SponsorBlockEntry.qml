import QtQuick
import BoxTube

// "SponsorBlock: Off ›" in the menus; it opens the SponsorBlock page (SponsorBlockPage.qml).
MenuEntry {
    glyph: ""
    label: qsTr("SponsorBlock")
    value: SponsorBlock.enabled ? qsTr("On") : qsTr("Off")
    chevron: true
}
