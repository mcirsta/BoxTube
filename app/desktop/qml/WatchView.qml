import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtCore
import BoxTube

// Watch page: the player with its controls over the picture, title, channel row, description, comments; the playlist
// being played and related videos (a column on the right, or below on a narrow window).
Item {
    id: root
    property alias player: player
    required property WatchPage page
    // Signed in: the account's like and subscription for this video (Account), for the buttons under the title.
    readonly property string accountVideo: Account.signedIn || Account.webSignedIn ? page.videoId : ""
    onAccountVideoChanged: Account.watch(accountVideo)
    Connections { target: Account; function onAccountChanged() { Account.watch(root.accountVideo) } }
    Component.onCompleted: Account.watch(accountVideo)   // made again when its tab is shown: the account's state of this video
    signal open(string videoId)
    signal openIn(string videoId, string playlistId, int playlistIndex)   // a video of the playlist being played
    signal openChannel(string channelId)
    signal openPlaylist(string playlistId)
    readonly property bool wide: width >= 1000

    // Fullscreen: the player takes the whole screen (button, double-click on the picture, F once the picture was
    // clicked; Esc or F leaves).
    property bool fullscreen: false
    property int windowedVisibility: Window.Windowed
    function setFullscreen(on) {
        const w = root.Window.window
        if (!w || on === fullscreen) return
        if (on) { windowedVisibility = w.visibility === Window.FullScreen ? Window.Windowed : w.visibility; w.visibility = Window.FullScreen }
        else w.visibility = windowedVisibility
        fullscreen = on
    }
    onVisibleChanged: if (!visible) setFullscreen(false)
    Shortcut { sequence: "Esc"; enabled: root.fullscreen; onActivated: root.setFullscreen(false) }

    // The player's choices, kept between runs: volume, mute, quality (Auto or a height), subtitles, speed, details.
    Settings {
        category: "player"
        property alias volume: player.volume
        property alias muted: player.muted
        property alias quality: player.preferredHeight
        property alias subtitleLanguage: player.subtitleLanguage
        property alias subtitles: player.subtitlesWanted
        property alias speed: player.speed
        property alias streamDetails: settings.details
    }

    // YouTube's keys on the watch page; a text field being typed in keeps its keys (Qt asks it first).
    readonly property bool keys: visible && root.page.videoId.length > 0
    function nudge() { keyShow.restart() }   // a key shows the control bar for a moment
    Timer { id: keyShow; interval: 2000 }
    function seekBy(d) { if (!player.live) { player.seek(Math.max(0, Math.min(player.duration, player.position + d))); nudge() } }
    function speedBy(d) {
        const steps = [0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.75, 2]
        const i = steps.indexOf(player.speed)
        player.speed = steps[Math.max(0, Math.min(steps.length - 1, (i < 0 ? 3 : i) + d))]
        flash(player.speed + "x")
    }
    // a short note in the picture for changes the control bar does not show (speed)
    property string note
    function flash(t) { note = t; noteTimer.restart(); nudge() }
    Timer { id: noteTimer; interval: 1000 }
    Shortcut { sequences: ["Space", "K"]; enabled: root.keys; onActivated: { player.togglePause(); root.nudge() } }
    Shortcut { sequence: "J"; enabled: root.keys; onActivated: root.seekBy(-10) }
    Shortcut { sequence: "L"; enabled: root.keys; onActivated: root.seekBy(10) }
    Shortcut { sequence: "Left"; enabled: root.keys; onActivated: root.seekBy(-5) }
    Shortcut { sequence: "Right"; enabled: root.keys; onActivated: root.seekBy(5) }
    Shortcut { sequence: "Up"; enabled: root.keys; onActivated: { player.muted = false; player.volume = player.volume + 5; root.nudge() } }
    Shortcut { sequence: "Down"; enabled: root.keys; onActivated: { player.volume = player.volume - 5; root.nudge() } }
    Shortcut { sequence: "M"; enabled: root.keys; onActivated: { player.muted = !player.muted; root.nudge() } }
    Shortcut { sequence: "F"; enabled: root.keys; onActivated: root.setFullscreen(!root.fullscreen) }
    Shortcut { sequence: "C"; enabled: root.keys && player.subtitles.length > 0; onActivated: { player.toggleSubtitles(); root.nudge() } }
    Shortcut { sequence: "Home"; enabled: root.keys; onActivated: root.seekBy(-player.position) }
    Shortcut { sequence: "End"; enabled: root.keys; onActivated: root.seekBy(player.duration) }
    Shortcut { sequence: ","; enabled: root.keys && player.paused; onActivated: player.frameStep(-1) }
    Shortcut { sequence: "."; enabled: root.keys && player.paused; onActivated: player.frameStep(1) }
    // One spelling each: Qt matches Shift+period as ">", "Shift+>" and "Shift+." alike, and two matches count as
    // ambiguous (activatedAmbiguously, not activated).
    Shortcut { sequence: "<"; enabled: root.keys; onActivated: root.speedBy(-1); onActivatedAmbiguously: root.speedBy(-1) }
    Shortcut { sequence: ">"; enabled: root.keys; onActivated: root.speedBy(1); onActivatedAmbiguously: root.speedBy(1) }
    Instantiator {   // 0-9: to that tenth of the video
        model: 10
        delegate: Shortcut {
            required property int index
            sequence: String(index)
            enabled: root.keys
            onActivated: root.seekBy(player.duration * index / 10 - player.position)
        }
    }
    Item {   // the player's place while fullscreen: over the whole window
        id: fullHost
        parent: root.Window.contentItem
        anchors.fill: parent
        z: 1000
        visible: root.fullscreen
    }

    // In a playlist the next video starts at the end of this one.
    Connections {
        target: player
        function onEnded() {
            if (!root.page.playlistId) return
            for (let i = 0; i < root.page.playlist.count; i++) {
                const v = root.page.playlist.videoAt(i)
                if (v.playlistIndex > root.page.playlistIndex) { root.openIn(v.videoId, root.page.playlistId, v.playlistIndex); return }
            }
        }
    }

    property alias flick: flick
    function scrollTop() { flick.contentY = 0 }
    // comments are asked for once the reader scrolls toward them, as on youtube.com
    function maybeLoadComments() {
        if (root.page.hasComments && !root.page.comments.loaded && !root.page.busy
            && flick.contentY + flick.height > comments.mapToItem(layout, 0, 0).y - 400)
            root.page.comments.loadFor(root.page)
    }
    Connections { target: root.page; function onChanged() { Qt.callLater(root.maybeLoadComments) } }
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

    WheelScroll { view: flick; passOver: [panel] }   // browser-like wheel steps; the playlist scrolls by itself
    Flickable {
        id: flick
        acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
        anchors.fill: parent
        contentWidth: width
        contentHeight: layout.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        onContentYChanged: {
            root.maybeLoadComments()
            if (contentY + height <= contentHeight - 800) return
            root.page.related.loadMore()
            if (root.page.comments.loaded) root.page.comments.loadMore()
        }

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

                Item {
                    id: videoSlot
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(width * 9 / 16, root.height * 0.78)
                Rectangle {
                    id: video
                    parent: root.fullscreen ? fullHost : videoSlot
                    anchors.fill: parent
                    color: "black"
                    radius: root.fullscreen ? 0 : 12

                    PlayerItem {
                        id: player
                        anchors.fill: parent
                        subtitleLift: controls.shown && height > 0 ? 96 / height : 0   // above the control bar while it shows
                    }
                    Label {   // subtitles, where the player leaves them to the page (sizes of a 720-line picture)
                        readonly property real unit: parent.height / 720
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: (22 + player.subtitleLift * 720) * unit
                        width: parent.width - 50 * unit
                        visible: text.length > 0
                        text: player.subtitleText
                        textFormat: Text.PlainText
                        color: "white"
                        font.pixelSize: Math.max(12, 38 * unit)
                        style: Text.Outline
                        styleColor: "black"
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                    // Audio only (Quality menu): the video's picture in place of the video, and a quiet mark saying so.
                    RoundedImage {
                        anchors.fill: parent
                        visible: player.audioOnly
                        url: player.audioOnly ? player.thumbnail : ""
                        radius: video.radius
                        placeholder: "black"
                    }
                    Rectangle {
                        visible: player.audioOnly
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.margins: 14
                        width: audioMark.implicitWidth + 20
                        height: 26
                        radius: 13
                        color: "#80000000"
                        opacity: 0.85
                        Row {
                            id: audioMark
                            anchors.centerIn: parent
                            spacing: 6
                            Glyph { code: "\uE7F6"; font.pixelSize: 13; color: "white"; anchors.verticalCenter: parent.verticalCenter }
                            Label { text: qsTr("Audio only"); color: "white"; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                        }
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
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: parent.height * 0.12
                        visible: noteTimer.running
                        text: root.note
                        color: "white"
                        font.pixelSize: 18
                        padding: 10
                        leftPadding: 16
                        rightPadding: 16
                        background: Rectangle { radius: 8; color: "#99000000" }
                    }
                    // A click on the picture pauses or resumes; a double click goes fullscreen and back, at its release
                    // (its first click counted as a click already: undone at the second press, so the video goes on as it was):
                    // macOS drops a release that comes during its fullscreen animation, and the button then counted as held.
                    MouseArea {
                        property bool doubled: false
                        anchors.fill: parent
                        onClicked: { video.forceActiveFocus(); player.togglePause() }   // the keys go to the player, not a search field
                        onDoubleClicked: { doubled = true; player.togglePause() }
                        onReleased: if (doubled) { doubled = false; root.setFullscreen(!root.fullscreen) }
                        onCanceled: doubled = false
                        cursorShape: root.fullscreen && !controls.shown ? Qt.BlankCursor : Qt.ArrowCursor
                    }
                    // The pointer over the player, the controls included: a MouseArea's hover would pass to the
                    // buttons under the pointer, hide the controls, get it back and show them again (a blinking bar).
                    // The bar stays while the pointer rests on it (the seek bar and the buttons).
                    HoverHandler {
                        id: pointer
                        property point last: Qt.point(-1, -1)
                        // Qt also sends hover events to a pointer at rest whenever what is under it changes (the
                        // picture, the time): only a real move shows the bar again.
                        onPointChanged: {
                            const p = point.position
                            if (Math.abs(p.x - last.x) < 1 && Math.abs(p.y - last.y) < 1) return
                            last = p
                            idle.restart()
                        }
                    }
                    Timer { id: idle; interval: 2500 }

                    Rectangle {   // SponsorBlock: "Skipped: Sponsor   Undo", for a few seconds after a skip
                        id: skipNote
                        property string what
                        visible: skipTimer.running
                        anchors.left: parent.left; anchors.bottom: parent.bottom
                        anchors.leftMargin: 14; anchors.bottomMargin: controls.shown ? 100 : 14
                        width: skipRow.implicitWidth + 28; height: 34; radius: 17
                        color: "#cc000000"
                        Row {
                            id: skipRow
                            anchors.centerIn: parent
                            spacing: 14
                            Label { text: qsTr("Skipped: %1").arg(skipNote.what); color: "white"; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
                            AbstractButton {
                                anchors.verticalCenter: parent.verticalCenter
                                onClicked: { player.undoSponsorSkip(); skipTimer.stop() }
                                contentItem: Label { text: qsTr("Undo"); color: "white"; font.pixelSize: 13; font.weight: Font.Bold; font.underline: parent.hovered }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                            }
                        }
                        Timer { id: skipTimer; interval: 6000 }
                        Connections { target: player; function onSponsorSkipped(category) { skipNote.what = category; skipTimer.restart() } }
                    }

                    // controls over the picture: shown while the pointer moves over it or when paused
                    Item {
                        id: controls
                        anchors.fill: parent
                        readonly property bool shown: player.paused || (pointer.hovered && (idle.running || pointer.point.position.y > height - (buttons.height + seekBar.height + 8))) || seekBar.pressed || volume.pressed || settings.opened || shareMenu.opened || downloadMenu.opened || keyShow.running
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
                        AbstractButton {   // SponsorBlock: to the moment the video is really about, until it is reached
                            visible: !player.live && player.sponsorHighlight >= 0 && player.position < player.sponsorHighlight - 1
                            anchors.right: parent.right; anchors.bottom: seekBar.top
                            anchors.rightMargin: 14; anchors.bottomMargin: 4
                            leftPadding: 12; rightPadding: 12; topPadding: 6; bottomPadding: 6
                            onClicked: player.seek(player.sponsorHighlight)
                            background: Rectangle { radius: height / 2; color: parent.hovered ? "#e6000000" : "#b3000000" }
                            contentItem: Row {
                                spacing: 6
                                Glyph { code: "\uE893"; color: "white"; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                                Label { text: qsTr("Jump to highlight"); color: "white"; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
                            }
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                        }
                        Slider {
                            id: seekBar
                            visible: !player.live
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: buttons.top
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            from: 0
                            to: Math.max(player.duration, 1)
                            value: pressed ? value : player.position
                            onPressedChanged: if (!pressed) player.seek(value)
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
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
                                Repeater {   // SponsorBlock's marked stretches, in their categories' colours
                                    model: player.sponsorMarks
                                    delegate: Rectangle {
                                        required property var modelData
                                        x: modelData.start / Math.max(player.duration, 1) * parent.width
                                        width: Math.max(3, (modelData.end - modelData.start) / Math.max(player.duration, 1) * parent.width)
                                        height: parent.height
                                        color: modelData.color
                                    }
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
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                onClicked: player.togglePause()
                                contentItem: Glyph { code: player.paused ? "\uE768" : "\uE769"; color: "white"; font.pixelSize: 18 }   // play or pause
                            }
                            AbstractButton {   // mute (M): a speaker, struck through while muted or at 0
                                Layout.preferredWidth: 32
                                Layout.preferredHeight: 36
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                hoverEnabled: true
                                onClicked: player.muted = !player.muted
                                ToolTip.visible: hovered
                                ToolTip.text: player.muted ? qsTr("Unmute (m)") : qsTr("Mute (m)")
                                contentItem: Glyph {   // the speaker: struck through while muted or at 0, louder with more waves
                                    code: player.muted || player.volume <= 0 ? "\uE74F" : player.volume < 34 ? "\uE993" : player.volume < 67 ? "\uE994" : "\uE995"
                                    color: "white"; font.pixelSize: 18
                                }
                            }
                            Slider {
                                id: volume
                                Layout.preferredWidth: 80
                                from: 0
                                to: 100
                                value: player.muted ? 0 : player.volume
                                onMoved: { player.muted = false; player.volume = value }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                background: Rectangle {   // thin, like the seek bar
                                    x: volume.leftPadding
                                    y: volume.topPadding + volume.availableHeight / 2 - height / 2
                                    width: volume.availableWidth
                                    height: 3
                                    radius: 1.5
                                    color: "#66ffffff"
                                    Rectangle { width: volume.visualPosition * parent.width; height: parent.height; radius: 1.5; color: "white" }
                                }
                                handle: Rectangle {
                                    x: volume.leftPadding + volume.visualPosition * (volume.availableWidth - width)
                                    y: volume.topPadding + volume.availableHeight / 2 - height / 2
                                    width: 12
                                    height: 12
                                    radius: 6
                                    color: "white"
                                }
                            }
                            Label {
                                text: player.live ? qsTr("LIVE") : root.clock(player.position) + " / " + root.clock(player.duration)
                                color: player.live ? "#ff4e45" : "white"
                                font.bold: player.live
                                font.pixelSize: 13
                            }
                            Item { Layout.fillWidth: true }
                            Label {   // the formats playing, when "Stream details" is on in the settings menu
                                visible: settings.details
                                // gives way to the buttons when the window is narrow: shortened with "…"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.maximumWidth: implicitWidth
                                elide: Text.ElideRight
                                text: player.streamInfo
                                color: "#ccffffff"
                                font.pixelSize: 12
                            }
                            AbstractButton {   // subtitles on or off (PlayerItem::toggleSubtitles picks the language)
                                id: ccButton
                                visible: player.subtitles.length > 0
                                Layout.preferredWidth: 36
                                Layout.preferredHeight: 36
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                hoverEnabled: true
                                onClicked: player.toggleSubtitles()
                                ToolTip.visible: hovered
                                ToolTip.text: player.subtitle >= 0 ? qsTr("Subtitles off") : qsTr("Subtitles")
                                contentItem: Item {
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 24; height: 18; radius: 3
                                        color: "transparent"; border.color: "white"; border.width: 2
                                        Label { anchors.centerIn: parent; text: "CC"; color: "white"; font.pixelSize: 10; font.bold: true }
                                    }
                                    Rectangle {   // red underline while on
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        y: parent.height / 2 + 12
                                        width: 24; height: 3; radius: 1.5
                                        color: Theme.progress
                                        visible: player.subtitle >= 0
                                    }
                                }
                            }
                            AbstractButton {   // download (DownloadMenu); while saving, how far it is
                                id: downloadButton
                                focusPolicy: Qt.NoFocus   // Space stays with the player
                                visible: Downloads.choices.length > 0 || Downloads.busy
                                Layout.preferredWidth: Downloads.busy ? 40 + downloadProgress.implicitWidth : 36
                                Layout.preferredHeight: 36
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                hoverEnabled: true
                                onClicked: downloadMenu.opened ? downloadMenu.close() : downloadMenu.open()
                                ToolTip.visible: hovered && !downloadMenu.opened
                                ToolTip.text: qsTr("Download")
                                contentItem: Row {
                                    Glyph { width: 36; height: 36; code: "\uE896"; color: "white"; font.pixelSize: 18 }
                                    Label {
                                        id: downloadProgress
                                        visible: Downloads.busy
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: Downloads.progress >= 0 ? Math.round(Downloads.progress * 100) + "%" : "…"
                                        color: "white"
                                        font.pixelSize: 13
                                    }
                                }
                                DownloadMenu {
                                    id: downloadMenu
                                    x: downloadButton.width - width
                                    y: -height - 12
                                }
                            }
                            AbstractButton {   // share: the video's link (ShareMenu)
                                id: shareButton
                                focusPolicy: Qt.NoFocus   // Space stays with the player
                                Layout.preferredWidth: 36
                                Layout.preferredHeight: 36
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                hoverEnabled: true
                                onClicked: shareMenu.opened ? shareMenu.close() : shareMenu.open()
                                ToolTip.visible: hovered && !shareMenu.opened
                                ToolTip.text: qsTr("Share")
                                contentItem: Glyph { code: "\uE72D"; color: "white"; font.pixelSize: 18 }
                                ShareMenu {
                                    id: shareMenu
                                    player: root.player
                                    x: shareButton.width - width
                                    y: -height - 12
                                }
                            }
                            AbstractButton {   // settings: quality, audio track, subtitles, speed
                                id: gear
                                Layout.preferredWidth: 36
                                Layout.preferredHeight: 36
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                hoverEnabled: true
                                onClicked: settings.opened ? settings.close() : settings.open()
                                ToolTip.visible: hovered && !settings.opened
                                ToolTip.text: qsTr("Settings")
                                contentItem: Glyph { code: "\uE713"; color: "white"; font.pixelSize: 18 }   // a gear
                                PlayerSettings {
                                    id: settings
                                    player: root.player
                                    x: gear.width - width
                                    y: -height - 12
                                }
                            }
                            AbstractButton {   // fullscreen and back
                                Layout.preferredWidth: 36
                                Layout.preferredHeight: 36
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                hoverEnabled: true
                                onClicked: root.setFullscreen(!root.fullscreen)
                                ToolTip.visible: hovered
                                ToolTip.text: root.fullscreen ? qsTr("Exit full screen (Esc)") : qsTr("Full screen (F)")
                                contentItem: Glyph { code: root.fullscreen ? "\uE73F" : "\uE740"; color: "white"; font.pixelSize: 18 }   // out to full screen, back in
                            }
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
                Rectangle {   // SponsorBlock: the whole video is one kind ("Whole video: Sponsor")
                    visible: player.sponsorLabel.length > 0
                    Layout.preferredWidth: wholeLabel.implicitWidth + 12
                    Layout.preferredHeight: wholeLabel.implicitHeight + 4
                    radius: 4
                    color: Theme.tint
                    Label {
                        id: wholeLabel
                        anchors.centerIn: parent
                        text: qsTr("Whole video: %1").arg(player.sponsorLabel)
                        color: Theme.text
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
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
                        HoverHandler { id: channelHover; cursorShape: Qt.PointingHandCursor }
                        Label {
                            font.underline: channelHover.hovered   // like a link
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
                    // Signed in: Subscribe / Subscribed, acting on the account (shown once its state is known)
                    Pill {
                        visible: (Account.signedIn || Account.webSignedIn) && Account.videoKnown && root.page.channelId.length > 0
                        Layout.leftMargin: 12
                        Layout.preferredHeight: 36
                        text: Account.subscribed ? "Subscribed" : "Subscribe"
                        strong: !Account.subscribed
                        onClicked: Account.setSubscribed(!Account.subscribed, root.page.channelId)
                    }
                    Item { Layout.fillWidth: true }
                    // Signed in: like, dislike, and adding to playlists (Watch later and the account's own; TV sign-in)
                    Row {
                        visible: (Account.signedIn || Account.webSignedIn) && Account.videoKnown
                        spacing: 8
                        Row {
                            Pill {
                                text: "👍 " + (root.page.likes || "Like")
                                selected: Account.like > 0
                                leftHalf: true
                                onClicked: Account.setLike(Account.like > 0 ? 0 : 1)
                            }
                            Rectangle { width: 1; height: 36; color: Theme.border }
                            Pill {
                                text: "👎"
                                selected: Account.like < 0
                                rightHalf: true
                                onClicked: Account.setLike(Account.like < 0 ? 0 : -1)
                            }
                        }
                        Pill {
                            id: addButton
                            visible: Account.signedIn
                            text: Account.saved ? "✓ In playlist" : "＋ Add to playlist"
                            selected: Account.saved
                            onClicked: listMenu.opened ? listMenu.close() : listMenu.open()
                            // the playlists, each ticked when it holds this video; a click adds or removes it
                            Popup {
                                id: listMenu
                                y: addButton.height + 6
                                x: addButton.width - width
                                width: 300
                                height: menuColumn.implicitHeight
                                padding: 0
                                margins: 12   // kept inside the window: it moves up when the form needs room
                                onClosed: { newName.text = ""; creating = false }
                                property bool creating: false
                                background: Rectangle { radius: 12; color: Theme.surface; border.color: Theme.border }
                                contentItem: Column {
                                    id: menuColumn
                                    Label { leftPadding: 16; topPadding: 14; bottomPadding: 8; text: "Save to"; color: Theme.text; font.pixelSize: 16; font.weight: Font.Medium }
                                    Repeater {
                                        model: Account.playlists
                                        delegate: AbstractButton {
                                            id: entry
                                            required property var modelData
                                            width: 300
                                            height: 40
                                            hoverEnabled: true
                                            onClicked: Account.setInPlaylist(modelData.id, !modelData.contains)
                                            background: Rectangle { color: entry.hovered ? Theme.tint : "transparent" }
                                            contentItem: Row {
                                                leftPadding: 16
                                                spacing: 12
                                                Rectangle {   // the tick box
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: 18; height: 18; radius: 3
                                                    color: entry.modelData.contains ? Theme.text : "transparent"
                                                    border.color: Theme.text
                                                    border.width: 2
                                                    Label { anchors.centerIn: parent; visible: entry.modelData.contains; text: "✓"; color: Theme.background; font.pixelSize: 13; font.weight: Font.Bold }
                                                }
                                                Label {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: 160
                                                    text: entry.modelData.title
                                                    color: Theme.text
                                                    font.pixelSize: 14
                                                    elide: Text.ElideRight
                                                }
                                                Label {   // who can see it, written out (a padlock read as "locked")
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: 66
                                                    horizontalAlignment: Text.AlignRight
                                                    text: ({ PRIVATE: "Private", UNLISTED: "Unlisted", PUBLIC: "Public" })[entry.modelData.privacy] || ""
                                                    color: Theme.secondary
                                                    font.pixelSize: 12
                                                }
                                            }
                                        }
                                    }
                                    Label {   // a change YouTube refused
                                        visible: Account.actionError.length > 0
                                        width: 300
                                        leftPadding: 16; rightPadding: 16; bottomPadding: 10
                                        text: "Not changed: " + Account.actionError
                                        color: Theme.secondary
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                    Rectangle { width: 300; height: 1; color: Theme.border }
                                    Label {   // an account without a YouTube channel: YouTube refuses new playlists
                                        visible: !Account.hasChannel
                                        width: 300
                                        padding: 16
                                        text: "New playlists need a YouTube channel on this account. One can be made on youtube.com."
                                        color: Theme.secondary
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                    AbstractButton {   // "New playlist": a name, then Create (private, with this video in it)
                                        visible: !listMenu.creating && Account.hasChannel
                                        width: 300
                                        height: 44
                                        hoverEnabled: true
                                        onClicked: { listMenu.creating = true; newName.forceActiveFocus() }
                                        background: Rectangle { color: parent.hovered ? Theme.tint : "transparent"; radius: 12 }
                                        contentItem: Label { leftPadding: 16; text: "＋  New playlist"; color: Theme.text; font.pixelSize: 14; verticalAlignment: Text.AlignVCenter }
                                    }
                                    Column {
                                        visible: listMenu.creating
                                        padding: 16
                                        spacing: 10
                                        TextField {
                                            id: newName
                                            width: 268
                                            placeholderText: "Name"
                                            maximumLength: 150
                                            onAccepted: createButton.clicked()
                                        }
                                        Label { text: "Private: only you can see it"; color: Theme.secondary; font.pixelSize: 12 }
                                        Row {
                                            spacing: 8
                                            anchors.right: parent.right
                                            anchors.rightMargin: 16
                                            Pill { text: "Cancel"; onClicked: { listMenu.creating = false; newName.text = "" } }
                                            Pill {
                                                id: createButton
                                                text: "Create"
                                                strong: newName.text.trim().length > 0
                                                enabled: newName.text.trim().length > 0
                                                onClicked: { Account.createPlaylist(newName.text); listMenu.creating = false; newName.text = "" }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Rectangle {
                        visible: root.page.likes.length > 0 && !((Account.signedIn || Account.webSignedIn) && Account.videoKnown)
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

                Label {   // a like, subscription or save YouTube refused
                    Layout.fillWidth: true
                    visible: Account.actionError.length > 0
                    text: "Not changed: " + Account.actionError
                    color: Theme.secondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }

                // description: short header line and three lines; the whole text when opened
                Rectangle {
                    id: about
                    property bool open: false
                    visible: root.page.views.length > 0 || root.page.description.length > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: aboutText.implicitHeight + 24
                    radius: 12
                    color: aboutHover.hovered && !open ? Theme.hover : Theme.tint
                    HoverHandler { id: aboutHover }   // sees the pointer over the text too (its links take the MouseArea's hover)
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: about.open ? Qt.ArrowCursor : Qt.PointingHandCursor
                        onClicked: if (!about.open) about.open = true
                    }
                    ColumnLayout {
                        id: aboutText
                        Accessible.role: Accessible.Grouping
                        Accessible.name: root.page.description || ""   // for the description below, which is hidden from screen readers
                        x: 12
                        y: 12
                        width: parent.width - 24
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            text: about.open ? [root.page.views, root.page.date].filter(s => s).join("  ")
                                             : [root.page.shortViews || root.page.views, root.page.relativeDate || root.page.date].filter(s => s).join("  ")   // live: only the long forms
                            color: Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: root.linkify(root.page.description)
                            textFormat: Text.StyledText
                            Accessible.ignored: true   // Qt 6.12.1 crashes when asked for this text's links (QQuickTextPrivate::getLinks), seen on macOS
                            color: Theme.text
                            linkColor: Theme.link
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

                // ---- comments: count and order, then one row per comment with its replies
                ColumnLayout {
                    id: comments
                    Layout.fillWidth: true
                    Layout.topMargin: 12
                    visible: root.page.hasComments
                    spacing: 20
                    RowLayout {
                        spacing: 24
                        visible: root.page.comments.title.length > 0
                        Label {
                            text: root.page.comments.title
                            color: Theme.text
                            font.pixelSize: 20
                            font.weight: Font.Bold
                        }
                        Repeater {   // Top comments, Newest first
                            model: root.page.comments.chips
                            delegate: AbstractButton {
                                id: order
                                required property string modelData
                                required property int index
                                readonly property bool selected: index === root.page.comments.selectedChip
                                height: 32
                                leftPadding: 12
                                rightPadding: 12
                                hoverEnabled: true
                                onClicked: root.page.comments.openChip(index)
                                background: Rectangle { radius: 8; color: order.selected ? Theme.text : order.hovered ? Theme.hover : Theme.tint }
                                contentItem: Label {
                                    text: order.modelData
                                    color: order.selected ? Theme.background : Theme.text
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }
                    Repeater {
                        model: root.page.comments
                        delegate: CommentRow {
                            Layout.fillWidth: true
                            source: root.page.comments
                            onOpenChannel: id => root.openChannel(id)
                        }
                    }
                    BusyIndicator {
                        Layout.alignment: Qt.AlignHCenter
                        running: root.page.comments.busy
                        visible: running
                    }
                    Label {
                        visible: root.page.comments.error.length > 0
                        text: root.page.comments.error
                        color: Theme.secondary
                    }
                }
            }

            // ---- related videos
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: root.wide ? Theme.relatedWidth : -1
                Layout.maximumWidth: root.wide ? Theme.relatedWidth : 100000
                Layout.fillWidth: !root.wide
                spacing: 8

                // ---- the playlist being played: title, owner and position, its videos with the current one marked
                Rectangle {
                    visible: root.page.playlistId.length > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: 520
                    Layout.bottomMargin: 16
                    radius: 12
                    color: Theme.background
                    border.color: Theme.border
                    clip: true
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 1
                        spacing: 0
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: panelHead.implicitHeight + 24
                            color: Theme.tint
                            radius: 11
                            ColumnLayout {
                                id: panelHead
                                x: 16; y: 12
                                width: parent.width - 32
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: root.page.playlistTitle
                                        color: Theme.text
                                        font.pixelSize: 20
                                        font.weight: Font.Bold
                                        elide: Text.ElideRight
                                        TapHandler { onTapped: root.openPlaylist(root.page.playlistId) }
                                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                                    }
                                    AbstractButton {   // download the whole playlist (ListDownloadMenu)
                                        id: playlistDownload
                                        focusPolicy: Qt.NoFocus   // Space stays with the player
                                        Layout.preferredWidth: 32
                                        Layout.preferredHeight: 32
                                        hoverEnabled: true
                                        onClicked: playlistDownloadMenu.opened ? playlistDownloadMenu.close() : playlistDownloadMenu.open()
                                        ToolTip.visible: hovered && !playlistDownloadMenu.opened
                                        ToolTip.text: qsTr("Download the playlist")
                                        background: Rectangle { radius: 16; color: playlistDownload.hovered ? Theme.hover : "transparent" }
                                        contentItem: Glyph { code: "\uE896"; font.pixelSize: 16 }
                                        ListDownloadMenu {
                                            id: playlistDownloadMenu
                                            list: root.page.playlist
                                            title: root.page.playlistTitle
                                            x: playlistDownload.width - width
                                            y: playlistDownload.height + 4
                                        }
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: [root.page.playlistOwner, root.page.playlistCount > 0 ? (root.page.playlistIndex + 1) + " / " + root.page.playlistCount : ""]
                                          .filter(s => s.length > 0).join(" - ")
                                    color: Theme.secondary
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        Item {   // the list scrolls by itself (the page's wheel scrolling leaves it alone)
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                        ListView {
                            id: panel
                            acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
                            anchors.fill: parent
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: root.page.playlist
                            ScrollBar.vertical: ScrollBar {}
                            onCountChanged: positionCurrent.restart()
                            Timer {   // the current video in view once the entries are laid out
                                id: positionCurrent
                                interval: 0
                                onTriggered: {
                                    for (let i = 0; i < panel.count; i++)
                                    if (root.page.playlist.videoAt(i).playlistIndex === root.page.playlistIndex) { panel.positionViewAtIndex(i, ListView.Center); break }
                                }
                            }
                            delegate: AbstractButton {
                                id: entry
                                required property string videoId
                                required property string title
                                required property string channel
                                required property string duration
                                required property string thumbnail
                                required property int playlistIndex
                                readonly property bool current: playlistIndex === root.page.playlistIndex
                                width: ListView.view.width
                                height: 72
                                hoverEnabled: true
                                onClicked: if (!current) root.openIn(videoId, root.page.playlistId, playlistIndex)
                                background: Rectangle { color: entry.current ? Theme.current : entry.hovered ? Theme.tint : "transparent" }
                                contentItem: RowLayout {
                                    spacing: 8
                                    Label {
                                        Layout.preferredWidth: 24
                                        horizontalAlignment: Text.AlignHCenter
                                        text: entry.current ? "▶" : entry.playlistIndex + 1
                                        color: Theme.secondary
                                        font.pixelSize: 12
                                    }
                                    Thumbnail {
                                        Layout.preferredWidth: 100
                                        Layout.preferredHeight: 56
                                        url: entry.thumbnail
                                        duration: entry.duration
                                        radius: 8
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Label {
                                            Layout.fillWidth: true
                                            text: entry.title
                                            color: Theme.text
                                            font.pixelSize: 14
                                            font.weight: Font.Medium
                                            wrapMode: Text.Wrap
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: entry.channel
                                            color: Theme.secondary
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                        }
                                    }
                                }
                            }
                        }
                            WheelScroll { view: panel }   // the list scrolls on its own, as the page does
                        }
                    }
                }

                Repeater {
                    model: root.page.related
                    delegate: RelatedRow {
                        required property int type
                        required property string playlistId
                        Layout.fillWidth: true
                        onOpen: id => type === 2 ? root.openPlaylist(playlistId) : root.open(id)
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

    // A rounded button of the channel row; strong: dark (Subscribe), selected: filled (liked, saved); halves join
    // like and dislike into one pill.
    component Pill: AbstractButton {
        id: pill
        property bool strong: false
        property bool selected: false
        property bool leftHalf: false
        property bool rightHalf: false
        height: 36
        leftPadding: rightHalf ? 12 : 16
        rightPadding: leftHalf ? 12 : 16
        hoverEnabled: true
        background: Rectangle {
            radius: 18
            color: pill.strong || pill.selected ? Theme.text : pill.hovered ? Theme.hover : Theme.tint
            // square off the joined side
            Rectangle { visible: pill.leftHalf; anchors.right: parent.right; width: 18; height: parent.height; color: parent.color }
            Rectangle { visible: pill.rightHalf; anchors.left: parent.left; width: 18; height: parent.height; color: parent.color }
        }
        contentItem: Label {
            text: pill.text
            color: pill.strong || pill.selected ? Theme.background : Theme.text
            font.pixelSize: 14
            font.weight: Font.Medium
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
}
