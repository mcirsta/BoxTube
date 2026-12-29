import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The player's settings menu, opened from the gear in the control bar: a list of settings with their values, each
// opening its choices (Quality, Audio track, Subtitles, Playback speed).
Popup {
    id: root
    required property PlayerItem player
    property string page: ""   // "" the list, else "quality" | "audio" | "subtitles" | "speed"
    property bool details: false   // show the formats playing (resolution, codecs) in the control bar
    property bool hdrPossible: false
    onAboutToShow: hdrPossible = player.hdrPossible()   // the window may be on another screen now
    readonly property var speeds: [0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.75, 2]
    function speedLabel(s) { return s === 1 ? qsTr("Normal") : String(s) }

    width: 300
    padding: 8
    onClosed: page = ""
    background: Rectangle { radius: 12; color: "#e6202020" }

    component Row2: AbstractButton {   // one line: label left, value or check right
        id: line
        property string label
        property string value
        property bool ticked: false
        property bool more: false
        property bool choice: false   // in a list of choices: room for the tick
        width: parent ? parent.width : 0
        height: 40
        hoverEnabled: true
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        background: Rectangle { radius: 6; color: line.hovered ? "#33ffffff" : "transparent" }
        contentItem: Item {
            Label {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                text: (line.ticked ? "✓  " : line.choice ? "    " : "") + line.label
                color: "white"
                font.pixelSize: 14
                elide: Text.ElideRight
                width: parent.width - valueLabel.width - 36
            }
            Label {
                id: valueLabel
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: line.value + (line.more ? "  ›" : "")
                color: "#ccffffff"
                font.pixelSize: 14
            }
        }
    }

    contentItem: Column {
        // ---- the list
        Column {
            width: parent.width
            visible: root.page === ""
            Row2 {
                label: qsTr("Quality")
                more: true
                visible: root.player.qualities.length > 0
                value: root.player.quality === 0 ? qsTr("Auto") + (root.player.playingQuality ? " (" + root.player.playingQuality + ")" : "")
                                                 : root.player.qualities[root.player.quality] || ""
                onClicked: root.page = "quality"
            }
            Row2 {
                label: qsTr("Audio track")
                more: true
                visible: root.player.audioTracks.length > 1
                value: root.player.audioTracks[root.player.audioTrack] || ""
                onClicked: root.page = "audio"
            }
            Row2 {
                label: qsTr("Subtitles")
                more: true
                visible: root.player.subtitles.length > 0
                value: root.player.subtitle < 0 ? qsTr("Off") : root.player.subtitles[root.player.subtitle] || ""
                onClicked: root.page = "subtitles"
            }
            Row2 {
                label: qsTr("Playback speed")
                more: true
                value: root.speedLabel(root.player.speed)
                onClicked: root.page = "speed"
            }
            Row2 {   // where the player and the screen can show it; for videos that have it
                label: qsTr("HDR")
                visible: root.hdrPossible
                value: root.player.hdr ? qsTr("On") : qsTr("Off")
                onClicked: root.player.hdr = !root.player.hdr
            }
            Row2 {
                label: qsTr("Stream details")
                more: false
                value: root.details ? qsTr("On") : qsTr("Off")
                onClicked: root.details = !root.details
            }
        }

        // ---- one setting's choices
        Column {
            width: parent.width
            visible: root.page !== ""
            AbstractButton {
                width: parent.width
                height: 44
                hoverEnabled: true
                onClicked: root.page = ""
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                background: Rectangle { radius: 6; color: parent.hovered ? "#33ffffff" : "transparent" }
                contentItem: Label {
                    leftPadding: 12
                    verticalAlignment: Text.AlignVCenter
                    text: "‹  " + (root.page === "quality" ? qsTr("Quality") : root.page === "audio" ? qsTr("Audio track")
                                 : root.page === "subtitles" ? qsTr("Subtitles") : qsTr("Playback speed"))
                    color: "white"
                    font.pixelSize: 14
                    font.weight: Font.Medium
                }
            }
            Rectangle { width: parent.width; height: 1; color: "#40ffffff" }
            ListView {
                id: choices
                acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
                width: parent.width
                height: Math.min(contentHeight, 360)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                model: root.page === "quality" ? root.player.qualities
                     : root.page === "audio" ? root.player.audioTracks
                     : root.page === "subtitles" ? [qsTr("Off")].concat(root.player.subtitles)
                     : root.page === "speed" ? root.speeds.map(root.speedLabel) : []
                delegate: Row2 {
                    required property string modelData
                    required property int index
                    width: choices.width
                    choice: true
                    label: modelData
                    ticked: root.page === "quality" ? index === root.player.quality
                           : root.page === "audio" ? index === root.player.audioTrack
                           : root.page === "subtitles" ? index === root.player.subtitle + 1
                           : root.speeds[index] === root.player.speed
                    onClicked: {
                        if (root.page === "quality") root.player.setQuality(index)
                        else if (root.page === "audio") root.player.setAudioTrack(index)
                        else if (root.page === "subtitles") root.player.setSubtitle(index - 1)
                        else root.player.speed = root.speeds[index]
                        root.close()
                    }
                }
            }
        }
    }
}
