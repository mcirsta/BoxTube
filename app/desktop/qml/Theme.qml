pragma Singleton
import QtQuick

// Look of the desktop client: youtube.com's light layout (sizes and greys), under BoxTube's own name.
QtObject {
    readonly property color background: "#ffffff"
    readonly property color text: "#0f0f0f"
    readonly property color secondary: "#606060"
    readonly property color tint: "#f2f2f2"          // description box, chips, pressed rows
    readonly property color hover: "#e5e5e5"
    readonly property color border: "#d3d3d3"
    readonly property color progress: "#ff0033"
    readonly property color link: "#065fd4"
    readonly property int headerHeight: 56
    readonly property int relatedWidth: 402

    // Pictures go through the core: "image://bt/<encoded address>"
    function picture(url) { return url ? "image://bt/" + encodeURIComponent(url) : "" }
}
