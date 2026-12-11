import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import BoxTube

// Watch page: the player with its controls over the picture, title, channel row, description, related videos
// (a column on the right, or below on a narrow window).
Item {
    id: root
    property alias player: player
    required property WatchPage page
    signal open(string videoId)
    signal openChannel(string channelId)
    readonly property bool wide: width >= 1000

    function scrollTop() { flick.contentY = 0 }
    function clock(s) {
        s = Math.max(0, Math.floor(s))
        const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, sec = s % 60
        const mm = h > 0 && m < 10 ? "0" + m : "" + m
        return (h > 0 ? h + ":" : "") + mm + ":" + (sec < 10 ? "0" + sec : sec)
    }
    function linkify(t) {   // plain description to styled text with clickable addresses
        const esc = t.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        return esc.replace(/(https?:\/\/[^\s<]+)/g, '<a href="$1">$1</a>').replace(/\n/g, "<br>")
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: layout.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        onContentYChanged: if (contentY + height > contentHeight - 800) root.page.related.loadMore()

        GridLayout {
            id: layout
            x: 24
            y: 24
            width: flick.width - 48
            columns: root.wide ? 2 : 1
            columnSpacing: 24
            rowSpacing: 24

            // ---- primary column
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    id: video
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(width * 9 / 16, root.height * 0.78)
                    color: "black"
                    radius: 12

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
                        id: pointer
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: player.togglePause()
                        onPositionChanged: idle.restart()
                        onEntered: idle.restart()
                    }
                    Timer { id: idle; interval: 2500 }

                    // controls over the picture: shown while the pointer moves over it or when paused
                    Item {
                        id: controls
                        anchors.fill: parent
                        readonly property bool shown: player.paused || (pointer.containsMouse && idle.running) || seekBar.pressed || volume.pressed
                        opacity: shown ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity { NumberAnimation { duration: 150 } }
                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 110
                            radius: 12
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "#00000000" }
                                GradientStop { position: 1.0; color: "#b0000000" }
                            }
                        }
                        Slider {
                            id: seekBar
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: buttons.top
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            from: 0
                            to: Math.max(player.duration, 1)
                            value: pressed ? value : player.position
                            onPressedChanged: if (!pressed) player.seek(value)
                            background: Rectangle {
                                x: seekBar.leftPadding
                                y: seekBar.topPadding + seekBar.availableHeight / 2 - height / 2
                                width: seekBar.availableWidth
                                height: seekBar.hovered || seekBar.pressed ? 5 : 3
                                color: "#66ffffff"
                                Rectangle {
                                    width: seekBar.visualPosition * parent.width
                                    height: parent.height
                                    color: Theme.progress
                                }
                            }
                            handle: Rectangle {
                                x: seekBar.leftPadding + seekBar.visualPosition * (seekBar.availableWidth - width)
                                y: seekBar.topPadding + seekBar.availableHeight / 2 - height / 2
                                width: 13
                                height: 13
                                radius: 6.5
                                color: Theme.progress
                                visible: seekBar.hovered || seekBar.pressed
                            }
                        }
                        RowLayout {
                            id: buttons
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.leftMargin: 12
                            anchors.rightMargin: 16
                            anchors.bottomMargin: 8
                            height: 36
                            spacing: 12
                            AbstractButton {
                                Layout.preferredWidth: 36
                                Layout.preferredHeight: 36
                                onClicked: player.togglePause()
                                contentItem: Item {
                                    // play triangle or pause bars
                                    Canvas {
                                        anchors.centerIn: parent
                                        width: 20; height: 20
                                        property bool paused: player.paused
                                        onPausedChanged: requestPaint()
                                        onPaint: {
                                            const c = getContext("2d")
                                            c.reset(); c.fillStyle = "white"
                                            if (paused) { c.beginPath(); c.moveTo(4, 2); c.lineTo(18, 10); c.lineTo(4, 18); c.closePath(); c.fill() }
                                            else { c.fillRect(4, 2, 4, 16); c.fillRect(12, 2, 4, 16) }
                                        }
                                    }
                                }
                            }
                            Slider {
                                id: volume
                                Layout.preferredWidth: 80
                                from: 0
                                to: 100
                                value: player.volume
                                onMoved: player.volume = value
                            }
                            Label {
                                text: root.clock(player.position) + " / " + root.clock(player.duration)
                                color: "white"
                                font.pixelSize: 13
                            }
                            Item { Layout.fillWidth: true }
                            Label {
                                text: player.streamInfo
                                color: "#ccffffff"
                                font.pixelSize: 12
                            }
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: root.page.title || player.title
                    color: Theme.text
                    font.pixelSize: 20
                    font.weight: Font.Bold
                    wrapMode: Text.Wrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    visible: root.page.channel.length > 0
                    RoundedImage {
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                        url: root.page.avatar
                        radius: 20
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.openChannel(root.page.channelId) }
                    }
                    ColumnLayout {
                        id: channelText
                        spacing: 0
                        TapHandler { onTapped: root.openChannel(root.page.channelId) }   // the channel's page
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        Label {
                            text: root.page.channel + (root.page.verified ? "  ✓" : "")
                            color: Theme.text
                            font.pixelSize: 16
                            font.weight: Font.Medium
                        }
                        Label {
                            text: root.page.subscribers
                            color: Theme.secondary
                            font.pixelSize: 12
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        visible: root.page.likes.length > 0
                        Layout.preferredHeight: 36
                        Layout.preferredWidth: likesLabel.implicitWidth + 32
                        radius: 18
                        color: Theme.tint
                        Label {
                            id: likesLabel
                            anchors.centerIn: parent
                            text: "👍 " + root.page.likes
                            color: Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Medium
                        }
                    }
                }

                // description: short header line and three lines; the whole text when opened
                Rectangle {
                    id: about
                    property bool open: false
                    visible: root.page.views.length > 0 || root.page.description.length > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: aboutText.implicitHeight + 24
                    radius: 12
                    color: aboutArea.containsMouse && !open ? Theme.hover : Theme.tint
                    MouseArea {
                        id: aboutArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: about.open ? Qt.ArrowCursor : Qt.PointingHandCursor
                        onClicked: if (!about.open) about.open = true
                    }
                    ColumnLayout {
                        id: aboutText
                        x: 12
                        y: 12
                        width: parent.width - 24
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            text: about.open ? [root.page.views, root.page.date].filter(s => s).join("  ")
                                             : [root.page.shortViews, root.page.relativeDate].filter(s => s).join("  ")
                            color: Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: root.linkify(root.page.description)
                            textFormat: Text.StyledText
                            color: Theme.text
                            linkColor: "#065fd4"
                            font.pixelSize: 14
                            wrapMode: Text.Wrap
                            maximumLineCount: about.open ? 100000 : 3
                            elide: Text.ElideRight
                            onLinkActivated: link => Qt.openUrlExternally(link)
                        }
                        Label {
                            text: about.open ? qsTr("Show less") : qsTr("...more")
                            color: Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: about.open = !about.open
                            }
                        }
                    }
                }

                Label {
                    visible: root.page.error.length > 0
                    text: root.page.error
                    color: Theme.secondary
                }
            }

            // ---- related videos
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: root.wide ? Theme.relatedWidth : -1
                Layout.maximumWidth: root.wide ? Theme.relatedWidth : 100000
                Layout.fillWidth: !root.wide
                spacing: 8
                Repeater {
                    model: root.page.related
                    delegate: RelatedRow {
                        Layout.fillWidth: true
                        onOpen: id => root.open(id)
                    }
                }
                BusyIndicator {
                    Layout.alignment: Qt.AlignHCenter
                    running: root.page.busy || root.page.related.busy
                    visible: running
                }
            }
        }
    }
}
