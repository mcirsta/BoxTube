import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The menus' SponsorBlock page: a back arrow, the switch, then what to do with each kind of marked stretch (a click
// goes Skip, Show, Off: Show marks it on the seek bar only). The highlight and whole-video labels: Show or Off.
Column {
    id: root
    signal back()
    MenuEntry { width: root.width; glyph: ""; label: qsTr("SponsorBlock"); font.weight: Font.Medium; onClicked: root.back() }
    Rectangle { width: root.width; height: 1; color: Theme.border }
    Item { width: 1; height: 4 }
    MenuEntry {
        width: root.width
        glyph: ""
        label: qsTr("Skip marked parts of videos")
        toggle: SponsorBlock.enabled ? 1 : 0
        onClicked: SponsorBlock.enabled = !SponsorBlock.enabled
    }
    Column {
        width: root.width
        enabled: SponsorBlock.enabled
        opacity: enabled ? 1 : 0.45
        Repeater {
            model: SponsorBlock.categories
            delegate: MenuEntry {
                required property var modelData
                width: root.width
                swatch: modelData.color
                label: modelData.label
                value: modelData.mode === 2 ? qsTr("Skip") : modelData.mode === 1 ? qsTr("Show") : qsTr("Off")
                onClicked: SponsorBlock.cycle(modelData.name)
            }
        }
    }
    Label {
        width: root.width
        leftPadding: 16; rightPadding: 16; topPadding: 6; bottomPadding: 4
        text: qsTr("Parts marked by the users of SponsorBlock (sponsor.ajay.app), shared under CC BY-NC-SA 4.0. Only the first characters of a code made from the video's id are sent, so the server does not learn which video plays.")
        color: Theme.secondary
        font.pixelSize: 11
        wrapMode: Text.Wrap
    }
}
