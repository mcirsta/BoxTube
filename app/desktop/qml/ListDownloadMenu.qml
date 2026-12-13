import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import BoxTube

// Download a whole playlist: a kind for all its videos (MP4, best quality, M4A, Opus, MP3), saved one after another
// into a folder named after the playlist: inside the folder chosen here, or inside Downloads\BoxTube when the setting
// to save automatically is on (Downloads.autoSave).
Popup {
    id: root
    required property VideoList list
    required property string title
    width: 360
    padding: 8
    background: Rectangle { radius: 12; color: "#e6202020" }

    FolderDialog {
        id: folderDialog
        property int kind: -1
        title: qsTr("Save the playlist in")
        onAccepted: Downloads.startList(root.list, root.title, kind, selectedFolder)
    }
    function download(kind) {
        if (Downloads.autoSave) { Downloads.startList(root.list, root.title, kind); return }
        folderDialog.kind = kind
        folderDialog.open()
    }

    component Line: AbstractButton {   // one line: label left, detail right
        id: line
        property string label
        property string detail
        width: parent ? parent.width : 0
        height: 40
        hoverEnabled: true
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
        Line {   // the last one: saved (a click shows the folder or file), stopped or failed
            visible: !Downloads.busy && Downloads.status.length > 0
            label: Downloads.status
            detail: Downloads.file.length > 0 ? qsTr("Show in folder") : ""
            enabled: detail.length > 0
            onClicked: Downloads.showFile()
        }
        Rectangle { visible: Downloads.status.length > 0; width: parent.width; height: 1; color: "#33ffffff" }
        Repeater {
            model: Downloads.listChoices()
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
