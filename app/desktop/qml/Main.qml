import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtCore
import BoxTube

// youtube.com's pages in a native window: home, search results, watch, channel, playlist and Shorts pages. Lists come
// from the web client, logged out; signed in (opt-in, AccountButton), the home page and the account's lists
// (Subscriptions, History, Watch later, Liked videos, Playlists: the "subscriptions" page) come from the TV client.
ApplicationWindow {
    id: window
    property string initialLink
    property string page: "home"   // home | search | watch | channel | playlist | shorts | subscriptions
    property var history: []
    property string mineKind: "subscriptions"   // the account's list shown: subscriptions | history | playlists | playlist
    property string mineId                      // the playlist's id (playlist)
    property string mineTitle: "Latest"
    readonly property bool anySignedIn: Account.signedIn || Account.webSignedIn
    // the side menu: shown or not on most pages (kept between runs); on the watch and Shorts pages hidden until asked for
    Settings { id: sideSetting; category: "sidebar"; property bool open: true }
    property bool sideOnPlayer: false
    readonly property bool playerPage: page === "watch" || page === "shorts"
    readonly property bool sideShown: playerPage ? sideOnPlayer : sideSetting.open
    onPlayerPageChanged: sideOnPlayer = false
    function toggleSide() { if (playerPage) sideOnPlayer = !sideOnPlayer; else sideSetting.open = !sideSetting.open }
    readonly property string sideCurrent: page === "home" ? "home" : page === "channel" ? channelPage.channelId
                                        : page === "subscriptions" ? (mineKind === "playlist" ? mineId : mineKind) : ""
    width: 1400
    height: 900
    visible: true
    // the window's place and size, kept between runs (maximized comes back maximized, at its last normal size)
    Settings {
        id: placement
        category: "window"
        property int x: -1
        property int y: -1
        property int width: 1400
        property int height: 900
        property bool maximized: false
    }
    function restorePlacement() {
        width = placement.width; height = placement.height
        const on = Qt.application.screens.some(s => placement.x >= s.virtualX - 50 && placement.x < s.virtualX + s.width - 100
                                                  && placement.y >= s.virtualY - 50 && placement.y < s.virtualY + s.height - 100)
        if (placement.x !== -1 && on) { x = placement.x; y = placement.y }
        if (placement.maximized) showMaximized()
    }
    onClosing: {
        placement.maximized = visibility === Window.Maximized
        if (visibility === Window.Windowed) { placement.x = x; placement.y = y; placement.width = width; placement.height = height }
    }
    color: Theme.background
    // the controls' own colours (labels without a colour, text fields, menus, scroll bars) from the theme
    palette.window: Theme.background
    palette.windowText: Theme.text
    palette.base: Theme.surface
    palette.alternateBase: Theme.tint
    palette.text: Theme.text
    palette.button: Theme.tint
    palette.buttonText: Theme.text
    palette.brightText: Theme.text
    palette.highlight: Theme.link
    palette.highlightedText: "#ffffff"
    palette.light: Theme.tint
    palette.midlight: Theme.hover
    palette.mid: Theme.hover
    palette.dark: Theme.secondary
    palette.shadow: Theme.border
    palette.placeholderText: Theme.secondary
    palette.toolTipBase: Theme.surface
    palette.toolTipText: Theme.text
    title: page === "watch" && watchPage.title ? watchPage.title + " - BoxTube"
         : page === "channel" && channelPage.title ? channelPage.title + " - BoxTube"
         : page === "playlist" && playlistPage.title ? playlistPage.title + " - BoxTube"
         : page === "subscriptions" ? (mineKind === "subscriptions" ? "Subscriptions" : mineTitle) + " - BoxTube" : "BoxTube"

    function leave() {   // players stop when their page is left
        if (page === "watch") watchView.player.stop()
        if (page === "shorts") shortsView.stop()
    }
    function show(p) {
        if (p === page) return
        leave()
        history.push(page)
        page = p
    }
    function back() {
        if (history.length === 0) return
        leave()
        if (page === "watch") watchPage.clear()
        const to = history.pop()
        if (to.startsWith("subscriptions:")) {   // an earlier list of the account's (Playlists before one of them)
            const p = JSON.parse(to.slice(14))
            page = "subscriptions"
            loadMine(p.kind, p.id, p.title)
            return
        }
        page = to
        if (page === "watch" && watchPage.videoId) watchView.player.open(watchPage.videoId)   // the player stopped on leaving
        if (page === "shorts") shortsView.play()
    }
    function openLink(link) {   // a link keeps its start time (t=)
        const id = watchView.player.videoId(link)
        if (!id) return
        if (page !== "watch") { history.push(page); page = "watch" }
        watchView.player.open(link)
        watchPage.load(id)
        watchView.scrollTop()
    }
    function openChannel(id) {
        if (!id) return
        show("channel")   // from one channel to another the page is replaced, as on the watch page
        channelPage.load(id)
        channelView.scrollTop()
    }
    function openVideo(id) { openLink("https://www.youtube.com/watch?v=" + id) }
    function openIn(id, list, index) {   // a video of a playlist, with the playlist beside it
        if (!list) { openVideo(id); return }
        show("watch")
        watchView.player.open(id)
        watchPage.loadIn(id, list, index)
        watchView.scrollTop()
    }
    function openPlaylist(id) {
        if (!id) return
        show("playlist")
        playlistPage.load(id)
        playlistView.scrollTop()
    }
    function openShorts(ids, at) {
        if (!ids || ids.length === 0) return
        show("shorts")
        shortsView.start(ids, at)
        shortsView.forceActiveFocus()
    }
    function submit(text) {
        if (watchView.player.isLink(text)) { openLink(text); return }
        if (text.trim().length === 0) return
        show("search")
        searchFlick.contentY = 0
        searchList.search(text)
    }
    function goHome() {
        searchBar.text = ""
        show("home")
        grid.contentY = 0
        homeList.home()
    }
    function openSubscriptions() { openMine("subscriptions", "", "") }
    function openMine(kind, id, title) {
        if (!anySignedIn) return
        if (page === "subscriptions") {
            if (kind === mineKind && id === mineId) return
            history.push("subscriptions:" + JSON.stringify({ kind: mineKind, id: mineId, title: mineTitle }))
        } else show("subscriptions")
        loadMine(kind, id, title)
    }
    function loadMine(kind, id, title) {
        mineKind = kind; mineId = id || ""
        mineTitle = kind === "subscriptions" ? "Latest" : kind === "history" ? "History" : kind === "playlists" ? "Playlists" : (title || "Playlist")
        subsFlick.contentY = 0
        if (kind === "history") subsList.history()
        else if (kind === "playlists") subsList.myPlaylists()
        else if (kind === "playlist") subsList.myPlaylist(id)
        else subsList.subscriptions()
    }
    Connections {   // signed in or out: the home page becomes the account's, or the logged-out one again
        target: Account
        function onAccountChanged() {
            if (!anySignedIn && (page === "subscriptions" || history.some(h => h.startsWith("subscriptions")))) { page = "home"; history = [] }
            subsList.clear()
            grid.contentY = 0
            homeList.home()
        }
    }

    Component.onCompleted: {
        restorePlacement()
        homeList.home()
        if (initialLink) openLink(initialLink)
    }

    VideoList { id: homeList }
    VideoList { id: searchList }
    VideoList { id: subsList }
    WatchPage { id: watchPage }
    ChannelPage { id: channelPage }
    PlaylistPage { id: playlistPage }

    Shortcut { sequences: [StandardKey.Back, "Alt+Left"]; onActivated: back() }
    // page up / down as in a browser
    function scrollPage(d) {
        const f = [grid, searchFlick, watchView.flick, channelView.flick, playlistView.flick, null, subsFlick][["home", "search", "watch", "channel", "playlist", "shorts", "subscriptions"].indexOf(page)]
        if (!f) return
        f.contentY = Math.max(0, Math.min(f.contentHeight - f.height, f.contentY + d * f.height * 0.9))
    }
    Shortcut { sequence: StandardKey.MoveToNextPage; onActivated: scrollPage(1) }
    Shortcut { sequence: StandardKey.MoveToPreviousPage; onActivated: scrollPage(-1) }

    header: Rectangle {
        height: Theme.headerHeight
        color: Theme.background
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 16
            AbstractButton {   // shows or hides the side menu
                id: sideButton
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                hoverEnabled: true
                onClicked: window.toggleSide()
                background: Rectangle { radius: 20; color: sideButton.hovered ? Theme.hover : "transparent" }
                contentItem: Glyph { code: "\uE700" }
            }
            AbstractButton {
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                visible: window.history.length > 0 || window.page !== "home"
                onClicked: window.history.length > 0 ? back() : goHome()
                background: Rectangle { radius: 20; color: parent.hovered ? Theme.hover : "transparent" }
                contentItem: Image {   // an arrow inside a ring
                    source: Theme.dark ? "qrc:/ui/back-dark.svg" : "qrc:/ui/back-light.svg"
                    sourceSize: Qt.size(28, 28)
                    fillMode: Image.Pad
                }
                hoverEnabled: true
            }
            AbstractButton {   // logo and name: the home page
                onClicked: goHome()
                contentItem: Row {
                    spacing: 6
                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28
                        height: 28
                        source: "qrc:/icons/boxtube-128.png"
                        sourceSize: Qt.size(Math.ceil(28 * Screen.devicePixelRatio), Math.ceil(28 * Screen.devicePixelRatio))
                        smooth: true
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "BoxTube"
                        color: Theme.text
                        font.pixelSize: 20
                        font.weight: Font.Bold
                        font.letterSpacing: -0.5
                    }
                }
            }
            Item { Layout.fillWidth: true }
            SearchBar {
                id: searchBar
                Layout.preferredWidth: Math.min(640, window.width * 0.5)
                onSubmitted: text => submit(text)
            }
            Item { Layout.fillWidth: true }
            AbstractButton {   // the app's own settings (appearance); signed in, they are in the account's menu, as on the site
                id: moreButton
                visible: !window.anySignedIn
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                hoverEnabled: true
                onClicked: moreMenu.opened ? moreMenu.close() : moreMenu.open()
                background: Rectangle { radius: 20; color: moreButton.hovered || moreMenu.opened ? Theme.hover : "transparent" }
                contentItem: Label { text: "⋮"; font.pixelSize: 22; color: Theme.text; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                Popup {
                    id: moreMenu
                    y: moreButton.height + 6
                    x: moreButton.width - width
                    width: 300
                    padding: 0
                    topPadding: 8
                    bottomPadding: 8
                    property int page: 0   // 0 the menu, 1 Appearance, 2 SponsorBlock
                    onClosed: page = 0
                    background: Rectangle { radius: 12; color: Theme.surface; border.color: Theme.border }
                    contentItem: Column {
                        AppearancePage { width: 300; visible: moreMenu.page === 1; onBack: moreMenu.page = 0; onChosen: moreMenu.close() }
                        SponsorBlockPage { width: 300; visible: moreMenu.page === 2; onBack: moreMenu.page = 0 }
                        Column {
                            visible: moreMenu.page === 0
                            AppearanceEntry { width: 300; onClicked: moreMenu.page = 1 }
                            AudioOnlyChoice { width: 300; onChosen: moreMenu.close() }
                            SponsorBlockEntry { width: 300; onClicked: moreMenu.page = 2 }
                            DownloadChoices { width: 300; onChosen: moreMenu.close() }
                            StreamingChoices { width: 300; onChosen: moreMenu.close() }
                        }
                    }
                }
            }
            AccountButton {
                Layout.preferredWidth: Math.max(implicitWidth, 32)
            }
        }
    }

    // mouse "back" button, as in a browser
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.BackButton
        onClicked: back()
        z: 10
    }

    Sidebar {
        id: sidebar
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        visible: window.sideShown
        current: window.sideCurrent
        onOpenHome: window.goHome()
        onOpenMine: (kind, id, title) => window.openMine(kind, id, title)
        onOpenChannel: id => window.openChannel(id)
    }

    StackLayout {
        anchors.left: sidebar.visible ? sidebar.right : parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        currentIndex: ["home", "search", "watch", "channel", "playlist", "shorts", "subscriptions"].indexOf(window.page)

        // ---- home: topic chips over the video grid, or the page's own message ("Try searching to get started"
        //      until this visitor has watched something)
        Item {
            ListView {
                id: chipBar
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 24
                anchors.rightMargin: 24
                anchors.topMargin: 12
                height: homeList.chips.length > 0 ? 32 : 0
                visible: height > 0
                orientation: ListView.Horizontal
                spacing: 12
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: homeList.chips
                delegate: AbstractButton {
                    id: chip
                    required property string modelData
                    required property int index
                    readonly property bool selected: index === homeList.selectedChip
                    height: 32
                    leftPadding: 12
                    rightPadding: 12
                    hoverEnabled: true
                    onClicked: if (!selected) { grid.contentY = 0; homeList.openChip(index) }
                    background: Rectangle {
                        radius: 8
                        color: chip.selected ? Theme.text : chip.hovered ? Theme.hover : Theme.tint
                    }
                    contentItem: Label {
                        text: chip.modelData
                        color: chip.selected ? Theme.background : Theme.text
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
            WheelScroll { view: grid }   // browser-like wheel steps (also on the other pages)
            Flickable {
                id: grid
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.top: chipBar.bottom
                anchors.topMargin: 24
                contentWidth: width
                contentHeight: homeSections.implicitHeight + 48
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                onContentYChanged: if (contentY + height > contentHeight - 800) homeList.loadMore()
                Sections {
                    id: homeSections
                    x: 24
                    width: grid.width - 48
                    reflow: true
                    list: homeList
                    onOpen: (id, list, index) => window.openIn(id, list, index)
                    onOpenChannel: id => window.openChannel(id)
                    onOpenPlaylist: id => window.openPlaylist(id)
                    onOpenShorts: (ids, at) => window.openShorts(ids, at)
                }
            }
            Column {
                anchors.centerIn: parent
                spacing: 8
                visible: !homeList.busy && homeList.count === 0 && (homeList.message.length > 0 || homeList.error.length > 0)
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: homeList.error || homeList.message.split("\n")[0]
                    color: Theme.text
                    font.pixelSize: 24
                    font.weight: Font.Bold
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: homeList.error ? "" : homeList.message.split("\n").slice(1).join(" ")
                    color: Theme.secondary
                    font.pixelSize: 14
                }
            }
            BusyIndicator { anchors.centerIn: grid; running: homeList.busy && homeList.count === 0 }
        }

        // ---- search results
        Item {
            WheelScroll { view: searchFlick }
            Flickable {
                id: searchFlick
                anchors.fill: parent
                contentWidth: width
                contentHeight: searchSections.implicitHeight + 96
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                onContentYChanged: if (contentY + height > contentHeight - 800) searchList.loadMore()
                Sections {   // results one per row, with Shorts shelves between them
                    id: searchSections
                    x: (searchFlick.width - width) / 2
                    y: 16
                    width: Math.min(1096, searchFlick.width - 48)
                    rows: true
                    list: searchList
                    onOpen: (id, list, index) => window.openIn(id, list, index)
                    onOpenChannel: id => window.openChannel(id)
                    onOpenPlaylist: id => window.openPlaylist(id)
                    onOpenShorts: (ids, at) => window.openShorts(ids, at)
                }
                BusyIndicator {
                    x: (searchFlick.width - width) / 2
                    y: searchSections.y + searchSections.implicitHeight + 8
                    running: searchList.busy && searchList.count > 0
                }
            }
            BusyIndicator { anchors.centerIn: parent; running: searchList.busy && searchList.count === 0 }
            Label {
                anchors.centerIn: parent
                visible: !searchList.busy && searchList.count === 0 && searchList.error.length > 0
                text: searchList.error
                color: Theme.secondary
            }
        }

        // ---- watch page
        WatchView {
            id: watchView
            page: watchPage
            onOpen: id => window.openVideo(id)
            onOpenIn: (id, list, index) => window.openIn(id, list, index)
            onOpenChannel: id => window.openChannel(id)
            onOpenPlaylist: id => window.openPlaylist(id)
        }

        // ---- channel page
        ChannelView {
            id: channelView
            page: channelPage
            onOpen: (id, list, index) => window.openIn(id, list, index)
            onOpenChannel: id => window.openChannel(id)
            onOpenPlaylist: id => window.openPlaylist(id)
            onOpenShorts: (ids, at) => window.openShorts(ids, at)
        }

        // ---- playlist page
        PlaylistView {
            id: playlistView
            page: playlistPage
            onOpenIn: (id, list, index) => window.openIn(id, list, index)
            onOpenChannel: id => window.openChannel(id)
        }

        // ---- Shorts
        ShortsView {
            id: shortsView
            onOpenChannel: id => window.openChannel(id)
        }

        // ---- the account's lists: its subscriptions feed (newest first), history, playlists, one playlist, as a grid
        Item {
            WheelScroll { view: subsFlick }
            Flickable {
                id: subsFlick
                anchors.fill: parent
                contentWidth: width
                contentHeight: subsSections.implicitHeight + 96
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                onContentYChanged: if (contentY + height > contentHeight - 800) subsList.loadMore()
                Label {
                    x: 24
                    y: 20
                    text: window.mineTitle
                    color: Theme.text
                    font.pixelSize: 20
                    font.weight: Font.Bold
                }
                Sections {
                    id: subsSections
                    x: 24
                    y: 64
                    width: subsFlick.width - 48
                    list: subsList
                    onOpen: (id, list, index) => window.openIn(id, list, index)
                    onOpenChannel: id => window.openChannel(id)
                    // the account's playlists can be private: they open here, from the TV client, not as a web page
                    onOpenPlaylist: id => window.mineKind === "playlists" ? window.openMine("playlist", id, subsList.playlistTitle(id)) : window.openPlaylist(id)
                    onOpenShorts: (ids, at) => window.openShorts(ids, at)
                }
                BusyIndicator {
                    x: (subsFlick.width - width) / 2
                    y: subsSections.y + subsSections.implicitHeight + 8
                    running: subsList.busy && subsList.count > 0
                }
            }
            BusyIndicator { anchors.centerIn: parent; running: subsList.busy && subsList.count === 0 }
            Label {   // the reason, or the list's own message ("No videos in this playlist yet")
                anchors.centerIn: parent
                visible: !subsList.busy && subsList.count === 0 && (subsList.error.length > 0 || subsList.message.length > 0)
                text: subsList.error || subsList.message.split("\n")[0]
                color: Theme.secondary
            }
        }
    }
}
