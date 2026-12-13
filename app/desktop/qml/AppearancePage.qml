import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The menus' second page: a back arrow to the first, then the theme choices.
Column {
    id: root
    signal back()
    signal chosen()   // the menu closes
    MenuEntry { width: root.width; glyph: ""; label: qsTr("Appearance"); font.weight: Font.Medium; onClicked: root.back() }
    Rectangle { width: root.width; height: 1; color: Theme.border }
    Item { width: 1; height: 4 }
    ThemeChoices { width: root.width; onChosen: root.chosen() }
}
