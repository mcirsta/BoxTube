import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import BoxTube

// Download, opened from the control bar: the video in a chosen quality and file type, or its audio. Where to save is
// asked each time, or with the setting on (Downloads.autoSave) it goes straight into Downloads\BoxTube. The download
// goes on with the menu closed; the menu shows how far it is.
Popup {
    id: root
    width: 360
    padding: 8
    background: Rectangle { radius: 12; color: "#e6202020" }

    FileDialog {
        id: saveDialog
        property int choice: -1
        title: qsTr("Save as")
        fileMode: FileDialog.SaveFile
        onAccepted: Downloads.startTo(choice, selectedFile)
    }
    function download(index) {
        if (Downloads.autoSave) { Downloads.start(index); return }
        const file = Downloads.suggestedFile(index), name = String(file), ext = name.slice(name.lastIndexOf(".") + 1)
        saveDialog.choice = index
        saveDialog.nameFilters = [ext.toUpperCase() + " (*." + ext + ")"]
        saveDialog.currentFolder = String(file).replace(/\/[^\/]*$/, "")   // as in SaveLogs.qml
        saveDialog.selectedFile = file
        saveDialog.open()
    }

    component Line: AbstractButton {   // one line: label left, detail right
        id: line
        property string label
        property string detail
        width: parent ? parent.width : 0
        height: 40
        hoverEnabled: true
        HoverHandler { enabled: line.enabled; cursorShape: Qt.PointingHandCursor }
        background: Rectangle { radius: 6; color: line.hovered && line.enabled ? "#33ffffff" : "transparent" }
        contentItem: Item {
            Label {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                text: line.label
                color: line.enabled ? "white" : "#80ffffff"
                font.pixelSize: 14
                elide: Text.ElideRight
                width: parent.width - detailLabel.width - 36
            }
            Label {
                id: detailLabel
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: line.detail
                color: "#ccffffff"
                font.pixelSize: 13
            }
        }
    }

    contentItem: Column {
        Line {   // the download going on: how far; a click cancels
            visible: Downloads.busy
            label: Downloads.status
            detail: (Downloads.progress >= 0 ? Math.round(Downloads.progress * 100) + "%  " : "") + qsTr("Cancel")
            onClicked: Downloads.cancel()
        }
        Line {   // the last one: saved (a click shows it in its folder), cancelled or failed
            visible: !Downloads.busy && Downloads.status.length > 0
            label: Downloads.status
            detail: Downloads.file.length > 0 && Downloads.progress === 1 ? qsTr("Show in folder") : ""
            enabled: detail.length > 0
            onClicked: Downloads.showFile()
        }
        Rectangle { visible: Downloads.status.length > 0; width: parent.width; height: 1; color: "#33ffffff" }
        ScrollView {
            width: parent.width
            height: Math.min(choices.implicitHeight, 400)
            clip: true
            Component.onCompleted: contentItem.acceptedButtons = Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
            Column {
                id: choices
                width: root.availableWidth
                Repeater {
                    model: Downloads.choices
                    Line {
                        required property var modelData
                        required property int index
                        label: modelData.label
                        detail: modelData.detail
                        enabled: !Downloads.busy   // one at a time
                        onClicked: root.download(index)
                    }
                }
            }
        }
    }
}
