import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import BoxTube

// youtube.com's pages in a native window: home, search results, watch, channel, playlist and Shorts pages. Lists come
// from the web client, logged out; signed in (opt-in, AccountButton), the home page and the Subscriptions page are
// the account's own, from the TV client.
ApplicationWindow {
    id: window
    property string initialLink
    property string page: "home"   // home | search | watch | channel | playlist | shorts | subscriptions
    property var history: []
    width: 1400
    height: 900
    visible: true
    color: Theme.background
    title: page === "watch" && watchPage.title ? watchPage.title + " - BoxTube"
         : page === "channel" && channelPage.title ? channelPage.title + " - BoxTube"
         : page === "playlist" && playlistPage.title ? playlistPage.title + " - BoxTube"
         : page === "subscriptions" ? "Subscriptions - BoxTube" : "BoxTube"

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
        page = history.pop()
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
    function openSubscriptions() {
        if (!Account.signedIn) return
        show("subscriptions")
        subsFlick.contentY = 0
        subsList.subscriptions()
    }
    Connections {   // signed in or out: the home page becomes the account's, or the logged-out one again
        target: Account
        function onAccountChanged() {
            if (!Account.signedIn && page === "subscriptions") { page = "home"; history = [] }
            subsList.clear()
            grid.contentY = 0
            homeList.home()
        }
    }

    Component.onCompleted: {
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
            AbstractButton {
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                visible: window.history.length > 0 || window.page !== "home"
                onClicked: window.history.length > 0 ? back() : goHome()
                background: Rectangle { radius: 20; color: parent.hovered ? Theme.hover : "transparent" }
                contentItem: Label { text: "←"; font.pixelSize: 22; color: Theme.text; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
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
            AbstractButton {   // signed in: the subscriptions feed
                id: subsButton
                visible: Account.signedIn
                Layout.preferredHeight: 36
                leftPadding: 14
                rightPadding: 14
                hoverEnabled: true
                onClicked: openSubscriptions()
                background: Rectangle { radius: 18; color: window.page === "subscriptions" ? Theme.tint : subsButton.hovered ? Theme.hover : "transparent" }
                contentItem: Label { text: "Subscriptions"; color: Theme.text; font.pixelSize: 14; font.weight: Font.Medium; verticalAlignment: Text.AlignVCenter }
            }
            AccountButton {
                Layout.preferredWidth: Math.max(implicitWidth, 32)
                onOpenSubscriptions: window.openSubscriptions()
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

    StackLayout {
        anchors.fill: parent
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

        // ---- subscriptions: the account's feed, newest first, as a grid
        Item {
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
                    text: "Latest"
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
                    onOpenPlaylist: id => window.openPlaylist(id)
                    onOpenShorts: (ids, at) => window.openShorts(ids, at)
                }
                BusyIndicator {
                    x: (subsFlick.width - width) / 2
                    y: subsSections.y + subsSections.implicitHeight + 8
                    running: subsList.busy && subsList.count > 0
                }
            }
            BusyIndicator { anchors.centerIn: parent; running: subsList.busy && subsList.count === 0 }
            Label {
                anchors.centerIn: parent
                visible: !subsList.busy && subsList.count === 0 && subsList.error.length > 0
                text: subsList.error
                color: Theme.secondary
            }
        }
    }
}
