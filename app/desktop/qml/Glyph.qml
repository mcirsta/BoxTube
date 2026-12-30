import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// A line icon from Windows' own icon font (Segoe MDL2 Assets, on Windows 10 and 11); `code` is its character, e.g. ""
// (home). Elsewhere the matching symbol is drawn instead: the system's on macOS (src/macos.mm), ours on Linux (src/symbols_linux.cpp).
Label {
    id: root
    property string code
    readonly property bool symbols: Qt.platform.os !== "windows"
    text: symbols ? "" : code
    leftPadding: symbols ? font.pixelSize : 0   // an icon is as wide as its size, as in the font
    font.family: symbols ? Application.font.family : "Segoe MDL2 Assets"
    font.pixelSize: 18
    color: Theme.text
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter
    Image {
        readonly property real side: root.font.pixelSize
        visible: root.symbols
        width: side; height: side
        x: root.horizontalAlignment === Text.AlignHCenter ? Math.round((root.width - side) / 2) : 0
        y: Math.round((root.height - side) / 2)
        source: !root.symbols || root.code.length === 0 ? "" : "image://symbol/" + root.code.charCodeAt(0).toString(16) + "/" + Math.round(side * Screen.devicePixelRatio)
            + "/" + [root.color.a, root.color.r, root.color.g, root.color.b].map(v => Math.round(v * 255).toString(16).padStart(2, "0")).join("")
    }
}
