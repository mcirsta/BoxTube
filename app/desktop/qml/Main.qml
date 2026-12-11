import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import BoxTube

ApplicationWindow {
    id: window
    property string initialLink
    property bool watching: false
    width: 1280
    height: 800
    visible: true
    title: watching && player.title ? player.title + " - BoxTube" : "BoxTube"

    function clock(s) {
        s = Math.max(0, Math.floor(s))
        const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, sec = s % 60
        const mm = h > 0 && m < 10 ? "0" + m : "" + m
        return (h > 0 ? h + ":" : "") + mm + ":" + (sec < 10 ? "0" + sec : sec)
    }
    function watch(link) {
        watching = true
        player.open(link)
    }
    function browse() {
        player.stop()
        watching = false
    }
    function submit(text) {
        if (player.isLink(text)) { watch(text); return }
        if (text.trim().length === 0) return
        browse()
        videos.search(text)
    }

    Component.onCompleted: {
        if (initialLink) watch(initialLink)
        videos.home()
    }

    VideoList { id: videos }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 8
            ToolButton {
                text: qsTr("Home")
                onClicked: { browse(); search.text = ""; videos.home() }
            }
            TextField {
                id: search
                Layout.fillWidth: true
                Layout.maximumWidth: 640
                Layout.alignment: Qt.AlignHCenter
                placeholderText: qsTr("Search or paste a YouTube link")
                selectByMouse: true
                onAccepted: submit(text)
            }
            ToolButton {
                text: qsTr("Search")
                enabled: search.text.trim().length > 0
                onClicked: submit(search.text)
            }
        }
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: watching ? 1 : 0

        // ---- video grid: home page or search results
        Item {
            GridView {
                id: grid
                anchors.fill: parent
                anchors.margins: 12
                clip: true
                model: videos
                readonly property int columns: Math.max(1, Math.floor(width / 300))
                cellWidth: Math.floor(width / columns)
                cellHeight: cellWidth * 9 / 16 + 92
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    width: grid.cellWidth
                    height: grid.cellHeight
                    padding: 6
                    onClicked: watch("https://www.youtube.com/watch?v=" + videoId)
                    contentItem: ColumnLayout {
                        spacing: 4
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: width * 9 / 16
                            radius: 8
                            color: palette.mid
                            clip: true
                            Image {
                                anchors.fill: parent
                                source: "image://bt/" + encodeURIComponent(thumbnail)
                                sourceSize.width: Math.ceil(parent.width * Screen.devicePixelRatio)
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                            }
                            Label {
                                visible: text.length > 0
                                text: live === 1 ? qsTr("LIVE") : live === 2 ? qsTr("Upcoming") : duration
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: 6
                                leftPadding: 4; rightPadding: 4; topPadding: 1; bottomPadding: 1
                                color: "white"
                                font.pixelSize: 12
                                font.bold: true
                                background: Rectangle { radius: 3; color: live === 1 ? "#cc0000" : "#cc000000" }
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: title
                            font.bold: true
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: channel
                            opacity: 0.7
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: [views, published].filter(s => s.length > 0).join(" · ")
                            opacity: 0.7
                            elide: Text.ElideRight
                        }
                        Item { Layout.fillHeight: true }
                    }
                }
            }
            BusyIndicator {
                anchors.centerIn: parent
                running: videos.busy
            }
            Label {
                anchors.centerIn: parent
                visible: !videos.busy && videos.error.length > 0
                text: videos.error
                wrapMode: Text.Wrap
                width: Math.min(implicitWidth, parent.width - 40)
                horizontalAlignment: Text.AlignHCenter
            }
        }

        // ---- watch page
        ColumnLayout {
            spacing: 0
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "black"
                MpvItem {
                    id: player
                    anchors.fill: parent
                }
                BusyIndicator {
                    anchors.centerIn: parent
                    running: player.busy
                }
                Label {
                    anchors.centerIn: parent
                    visible: !player.busy && text.length > 0 && text !== qsTr("Loading")
                    text: player.status
                    color: "white"
                    font.pixelSize: 18
                    wrapMode: Text.Wrap
                    width: Math.min(implicitWidth, parent.width - 40)
                    horizontalAlignment: Text.AlignHCenter
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: player.togglePause()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 8
                spacing: 8
                Button {
                    text: player.paused ? qsTr("Play") : qsTr("Pause")
                    onClicked: player.togglePause()
                }
                Label { text: window.clock(player.position) }
                Slider {
                    Layout.fillWidth: true
                    from: 0
                    to: Math.max(player.duration, 1)
                    value: pressed ? value : player.position
                    onPressedChanged: if (!pressed) player.seek(value)
                }
                Label { text: window.clock(player.duration) }
                Label { text: player.streamInfo; opacity: 0.6 }
                Slider {
                    Layout.preferredWidth: 110
                    from: 0
                    to: 100
                    value: player.volume
                    onMoved: player.volume = value
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                Layout.bottomMargin: 12
                spacing: 12
                Button {
                    text: qsTr("Back")
                    onClicked: browse()
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: player.title
                        font.pixelSize: 18
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: player.channel
                        opacity: 0.7
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
