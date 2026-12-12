pragma Singleton
import QtQuick
import QtCore

// Look of the desktop client: youtube.com's layout (sizes and greys), light or dark, under BoxTube's own name.
// The appearance ("system", "light" or "dark") is kept between runs; "system" follows Windows' app mode, and the
// window frame follows the choice too (Qt's style hints).
QtObject {
    id: theme
    property Settings store: Settings {
        category: "appearance"
        property string mode: "system"
    }
    readonly property string mode: store.mode
    function setMode(m) { store.mode = m }
    readonly property bool dark: Qt.styleHints.colorScheme === Qt.ColorScheme.Dark
    onModeChanged: apply()
    Component.onCompleted: apply()
    function apply() {
        if (mode === "dark") Qt.styleHints.colorScheme = Qt.ColorScheme.Dark
        else if (mode === "light") Qt.styleHints.colorScheme = Qt.ColorScheme.Light
        else Qt.styleHints.colorScheme = undefined   // back to the system's
    }

    readonly property color background: dark ? "#0f0f0f" : "#ffffff"
    readonly property color surface: dark ? "#282828" : "#ffffff"      // menus and dialogs
    readonly property color text: dark ? "#f1f1f1" : "#0f0f0f"
    readonly property color secondary: dark ? "#aaaaaa" : "#606060"
    readonly property color tint: dark ? "#272727" : "#f2f2f2"         // description box, chips, pressed rows
    readonly property color hover: dark ? "#3f3f3f" : "#e5e5e5"
    readonly property color border: dark ? "#303030" : "#d3d3d3"
    readonly property color progress: "#ff0033"
    readonly property color link: dark ? "#3ea6ff" : "#065fd4"
    readonly property color linkHover: dark ? "#263850" : "#def1ff"    // under blue text buttons
    readonly property color focus: dark ? "#3ea6ff" : "#1c62b9"        // the search field's edge while typing
    readonly property color searchButton: dark ? "#222222" : "#f8f8f8"
    readonly property color current: dark ? "#2b2b38" : "#e9e9f6"      // the video playing in a playlist panel
    readonly property int headerHeight: 56
    readonly property int relatedWidth: 402

    // Pictures go through the core: "image://bt/<encoded address>"
    function picture(url) { return url ? "image://bt/" + encodeURIComponent(url) : "" }
}
