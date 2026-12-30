import QtQuick
import QtQuick.Dialogs
import BoxTube

// For the menus: BoxTube's logs in one zip, to send with a report (src/diagnostics.h). The file manager then shows it.
MenuEntry {
    id: root
    signal chosen()   // the menu closes
    glyph: "\uE9D9"
    label: qsTr("Save logs…")
    detail: qsTr("In a zip, to send with a report")
    onClicked: {
        const file = Logs.suggestedFile()
        saveDialog.currentFolder = String(file).replace(/\/[^\/]*$/, "")   // Linux's portal does not take it from the file
        saveDialog.selectedFile = file
        saveDialog.open(); root.chosen()
    }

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
        target: Logs
        function onFailed(why) { if (saveDialog.asked) { saveDialog.asked = false; failure.text = qsTr("The logs could not be saved: %1").arg(why); failure.open() } }
    }
}
