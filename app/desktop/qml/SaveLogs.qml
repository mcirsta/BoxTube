import QtQuick
import QtQuick.Dialogs
import BoxTube

// macOS and Windows, for the menus: BoxTube's logs in one zip, to send with a report (src/diagnostics.h). Finder or
// Explorer then shows it.
MenuEntry {
    id: root
    signal chosen()   // the menu closes
    visible: Qt.platform.os === "osx" || Qt.platform.os === "windows"
    glyph: "\uE9D9"
    label: qsTr("Save logs…")
    detail: qsTr("In a zip, to send with a report")
    onClicked: { saveDialog.selectedFile = Logs.suggestedFile(); saveDialog.open(); root.chosen() }

    FileDialog {
        id: saveDialog
        property bool asked: false
        title: qsTr("Save logs")
        fileMode: FileDialog.SaveFile
        nameFilters: ["ZIP (*.zip)"]
        onAccepted: { asked = true; Logs.save(selectedFile) }
    }
    MessageDialog { id: failure; title: qsTr("Save logs"); buttons: MessageDialog.Ok }
    Connections {
        target: root.visible ? Logs : null
        function onFailed(why) { if (saveDialog.asked) { saveDialog.asked = false; failure.text = qsTr("The logs could not be saved: %1").arg(why); failure.open() } }
    }
}
