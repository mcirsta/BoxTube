import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import BoxTube

// One tab: a browser of its own, with its page, Back history, lists and player. Main.qml shows one tab at a time and
// keeps the header and the side menu, which act on the tab shown.
// A tab starts as only what to load (`pending`, from Main.qml: a new tab, one reopened); it loads when first shown.
// Once made, its views and players stay for as long as the tab is open: a tab left only pauses its player, and comes
// back as it was. The watch and Shorts views (each a whole player) are made when the tab first needs them.
Item {
    id: tab
    property var pending: ({ kind: "home" })   // what to load when first shown (see run)
    property bool shown: false
    property string page: "home"   // home | search | watch | channel | playlist | shorts | subscriptions
    property var history: []
    property string query          // the search bar's text in this tab
    property string mineKind: "subscriptions"   // the account's list shown: subscriptions | history | playlists | playlist
    property string mineId                      // the playlist's id (playlist)
    property string mineTitle: "Latest"
    property bool sideOnPlayer: false   // the side menu, asked for on the watch or Shorts page
    property var shortsIds: []          // the Shorts being played, kept while another page of the tab is shown
    property int shortsAt: 0
    property bool stale: false          // signed in or out while not shown: the home list loads again when shown
    readonly property bool anySignedIn: Account.signedIn || Account.webSignedIn
    readonly property bool playerPage: page === "watch" || page === "shorts"
    onPlayerPageChanged: sideOnPlayer = false
    readonly property string sideCurrent: page === "home" ? "home" : page === "channel" ? channelPage.channelId
                                        : page === "subscriptions" ? (mineKind === "playlist" ? mineId : mineKind) : ""
    property bool made: false           // shown at least once: the views exist
    property bool hadWatch: false       // the same for the watch view and the Shorts view
    property bool hadShorts: false
    onPageChanged: { if (page === "watch") hadWatch = true; else if (page === "shorts") hadShorts = true }
    readonly property var v: views.item   // the views, once made
    readonly property var watchView: v ? v.watchView : null
    readonly property var shortsView: v ? v.shortsView : null
    function flick() {                  // the page's scrolling area
        return !v ? null : [v.grid, v.searchFlick, watchView ? watchView.flick : null, v.channelView.flick, v.playlistView.flick, null, v.subsFlick][["home", "search", "watch", "channel", "playlist", "shorts", "subscriptions"].indexOf(page)]
    }

    // For the tab strip and the window's title; before the tab loads, what it was opened with.
    readonly property string title: pending ? (pending.title || qsTr("New tab"))
        : page === "watch" ? (watchPage.title || qsTr("Loading…"))
        : page === "channel" ? (channelPage.title || qsTr("Loading…"))
        : page === "playlist" ? (playlistPage.title || qsTr("Loading…"))
        : page === "search" ? query
        : page === "shorts" ? qsTr("Shorts")
        : page === "subscriptions" ? (mineKind === "subscriptions" ? qsTr("Subscriptions") : mineTitle)
        : qsTr("Home")
    // a picture (the video's thumbnail, the channel's picture) or, without one, a page icon (glyph)
    readonly property string icon: pending ? (pending.icon || "")
        : page === "watch" && watchPage.videoId ? "https://i.ytimg.com/vi/" + watchPage.videoId + "/mqdefault.jpg"
        : page === "channel" ? channelPage.avatar : ""
    readonly property string glyph: page === "search" ? "\uE721" : page === "playlist" || page === "subscriptions" ? "\uE8FD"
                                  : page === "shorts" || page === "watch" ? "\uE714" : page === "channel" ? "\uE77B" : "\uE80F"

    // Shown or not (Main.qml, on switching tabs). Leaving pauses the player; showing loads what is pending, the first
    // time.
    function setShown(on) {
        if (on === shown) return
        shown = on
        if (!on) {
            const p = page === "watch" && watchView ? watchView.player : page === "shorts" && shortsView ? shortsView.player : null
            if (p && !p.paused) p.togglePause()
            if (watchView) watchView.setFullscreen(false)
            return
        }
        made = true
        if (pending) { const p = pending; pending = null; run(p); return }
        if (stale) { stale = false; homeList.home() }
        if (page === "shorts" && shortsView) shortsView.forceActiveFocus()
    }

    // What this tab shows, to open it again (a closed tab; later, the tabs of the last run): as `pending`.
    function describe() {
        const d = { title: title, icon: icon }
        if (pending) return pending
        if (page === "watch") {
            Object.assign(d, { kind: "watch", id: watchPage.videoId, t: watchView ? watchView.player.position : 0,
                               list: watchPage.playlistId, index: watchPage.playlistIndex })
        } else if (page === "channel") Object.assign(d, { kind: "channel", id: channelPage.channelId })
        else if (page === "playlist") Object.assign(d, { kind: "playlist", id: playlistPage.playlistId })
        else if (page === "search") Object.assign(d, { kind: "search", q: query })
        else if (page === "shorts") Object.assign(d, { kind: "shorts", ids: shortsView ? shortsView.ids : shortsIds, at: shortsView ? shortsView.at : shortsAt })
        else if (page === "subscriptions") Object.assign(d, { kind: "mine", mine: mineKind, id: mineId, mineTitle: mineTitle })
        else d.kind = "home"
        return d
    }
    function run(p) {
        if (p.kind === "watch" && p.id) {
            show("watch")
            watchView.player.openAt(p.id, p.t || 0, !!p.paused)
            if (p.list) watchPage.loadIn(p.id, p.list, p.index || 0); else watchPage.load(p.id)
            watchView.scrollTop()
        } else if (p.kind === "link") openLink(p.link)
        else if (p.kind === "channel") openChannel(p.id)
        else if (p.kind === "playlist") openPlaylist(p.id)
        else if (p.kind === "search") { query = p.q; submit(p.q) }
        else if (p.kind === "shorts") openShorts(p.ids, p.at)
        else if (p.kind === "mine" && anySignedIn) openMine(p.mine, p.id, p.mineTitle)
        else goHome()
    }

    function leave() {   // players stop when their page is left
        if (page === "watch" && watchView) watchView.player.stop()
        if (page === "shorts" && shortsView) { shortsIds = shortsView.ids; shortsAt = shortsView.at; shortsView.stop() }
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
        if (page === "shorts") { shortsView.start(shortsIds, shortsAt); shortsView.forceActiveFocus() }
    }
    function openLink(link) {   // a link keeps its start time (t=)
        const id = Links.videoId(link)
        if (!id) return
        if (page !== "watch") { leave(); history.push(page); page = "watch" }
        watchView.player.open(link)
        watchPage.load(id)
        watchView.scrollTop()
    }
    // A card asked for a new tab (NewTabOpener.qml): Main.qml opens one behind this tab, to load when first shown.
    signal newTabWanted(var spec)
    function inNewTab(spec) {
        if (!Links.takeNewTab()) return false
        spec.title = Links.newTabTitle()
        newTabWanted(spec)
        return true
    }
    function openChannel(id) {
        if (!id) return
        if (inNewTab({ kind: "channel", id: id })) return
        show("channel")   // from one channel to another the page is replaced, as on the watch page
        channelPage.load(id)
        v.channelView.scrollTop()
    }
    function openVideo(id) { openIn(id, "", -1) }
    function openIn(id, list, index) {   // a video of a playlist, with the playlist beside it
        if (inNewTab({ kind: "watch", id: id, list: list || "", index: index, icon: "https://i.ytimg.com/vi/" + id + "/mqdefault.jpg" })) return
        if (!list) { openLink("https://www.youtube.com/watch?v=" + id); return }
        show("watch")
        watchView.player.open(id)
        watchPage.loadIn(id, list, index)
        watchView.scrollTop()
    }
    function openPlaylist(id) {
        if (!id) return
        if (inNewTab({ kind: "playlist", id: id })) return
        show("playlist")
        playlistPage.load(id)
        v.playlistView.scrollTop()
    }
    function openShorts(ids, at) {
        if (!ids || ids.length === 0) return
        if (inNewTab({ kind: "shorts", ids: ids, at: at })) return
        show("shorts")
        shortsView.start(ids, at)
        shortsView.forceActiveFocus()
    }
    function submit(text) {
        if (Links.isLink(text)) { openLink(text); return }
        if (text.trim().length === 0) return
        query = text
        show("search")
        v.searchFlick.contentY = 0
        searchList.search(text)
    }
    function goHome() {
        query = ""
        show("home")
        v.grid.contentY = 0
        homeList.home()
    }
    function openMine(kind, id, title) {
        if (!anySignedIn) return
        if (page === "subscriptions") {
            if (kind === mineKind && id === mineId) { loadMine(kind, id, title); return }   // asked for again: loaded again
            history.push("subscriptions:" + JSON.stringify({ kind: mineKind, id: mineId, title: mineTitle }))
        } else show("subscriptions")
        loadMine(kind, id, title)
    }
    function loadMine(kind, id, title) {
        mineKind = kind; mineId = id || ""
        mineTitle = kind === "subscriptions" ? "Latest" : kind === "history" ? "History" : kind === "playlists" ? "Playlists" : (title || "Playlist")
        v.subsFlick.contentY = 0
        if (kind === "history") subsList.history()
        else if (kind === "playlists") subsList.myPlaylists()
        else if (kind === "playlist") subsList.myPlaylist(id)
        else subsList.subscriptions()
    }
    // page up / down as in a browser
    function scrollPage(d) {
        const f = flick()
        if (!f) return
        f.contentY = Math.max(0, Math.min(f.contentHeight - f.height, f.contentY + d * f.height * 0.9))
    }
    Connections {   // signed in or out: the home page becomes the account's, or the logged-out one again
        target: Account
        function onAccountChanged() {
            if (tab.pending) return
            if (!tab.anySignedIn && (tab.page === "subscriptions" || tab.history.some(h => h.startsWith("subscriptions")))) { tab.leave(); tab.page = "home"; tab.history = [] }
            subsList.clear()
            if (tab.v) tab.v.grid.contentY = 0
            if (tab.shown) homeList.home(); else tab.stale = true   // a tab not shown loads when shown: no burst of requests
        }
    }

    VideoList { id: homeList }
    VideoList { id: searchList }
    VideoList { id: subsList }
    WatchPage { id: watchPage }
    ChannelPage { id: channelPage }
    PlaylistPage { id: playlistPage }

    // The pages' views, made when the tab is first shown (a tab opened behind another, or reopened, costs nothing
    // until then) and kept from then on.
    Loader {
        id: views
        anchors.fill: parent
        active: tab.made
        sourceComponent: StackLayout {
            // for the tab's functions
            property alias grid: grid
            property alias searchFlick: searchFlick
            property alias subsFlick: subsFlick
            property alias channelView: channelView
            property alias playlistView: playlistView
            readonly property var watchView: watchLoader.item
            readonly property var shortsView: shortsLoader.item
            currentIndex: ["home", "search", "watch", "channel", "playlist", "shorts", "subscriptions"].indexOf(tab.page)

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
                    acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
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
                        onOpen: (id, list, index) => tab.openIn(id, list, index)
                        onOpenChannel: id => tab.openChannel(id)
                        onOpenPlaylist: id => tab.openPlaylist(id)
                        onOpenShorts: (ids, at) => tab.openShorts(ids, at)
                    }
                }
                Column {
                    id: emptyHome
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 640)
                    spacing: 8
                    visible: !homeList.busy && homeList.count === 0 && (homeList.message.length > 0 || homeList.error.length > 0)
                    readonly property bool cookies: homeList.cookiesWanted && !homeList.error
                    property string refused: ""
                    onVisibleChanged: refused = ""
                    Connections { target: Account; function onCookiesRefused(why) { emptyHome.refused = why } }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: emptyHome.cookies ? qsTr("YouTube needs your answer about cookies") : homeList.error || homeList.message.split("\n")[0]
                        color: Theme.text
                        font.pixelSize: 24
                        font.weight: Font.Bold
                    }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: emptyHome.cookies ? qsTr("YouTube fills your Home only if you accept its cookies, which it also uses to personalise what you see. Your sign-in in BoxTube has no yes saved: the question was not answered, or you rejected them. Allowing them here changes only BoxTube, not your browser.")
                                                : homeList.error ? "" : homeList.message.split("\n").slice(1).join(" ")
                        color: Theme.secondary
                        font.pixelSize: 14
                    }
                    Item { width: 1; height: 8; visible: emptyHome.cookies }
                    AbstractButton {
                        id: allowCookies
                        visible: emptyHome.cookies
                        anchors.horizontalCenter: parent.horizontalCenter
                        height: 36
                        leftPadding: 16
                        rightPadding: 16
                        hoverEnabled: true
                        onClicked: { emptyHome.refused = ""; Account.allowCookies() }
                        background: Rectangle { radius: 18; color: allowCookies.hovered ? Theme.linkHover : "transparent"; border.color: Theme.border }
                        contentItem: Label { text: qsTr("Allow YouTube cookies"); color: Theme.link; font.pixelSize: 14; font.weight: Font.Medium; verticalAlignment: Text.AlignVCenter }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                    Label {
                        width: parent.width
                        visible: emptyHome.refused.length > 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: qsTr("That did not work: %1").arg(emptyHome.refused)
                        color: Theme.progress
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
                    acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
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
                        onOpen: (id, list, index) => tab.openIn(id, list, index)
                        onOpenChannel: id => tab.openChannel(id)
                        onOpenPlaylist: id => tab.openPlaylist(id)
                        onOpenShorts: (ids, at) => tab.openShorts(ids, at)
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

            // ---- watch page: made when the tab first opens a video (a player is costly)
            Loader {
                id: watchLoader
                active: tab.hadWatch
                sourceComponent: WatchView {
                    page: watchPage
                    onOpen: id => tab.openVideo(id)
                    onOpenIn: (id, list, index) => tab.openIn(id, list, index)
                    onOpenChannel: id => tab.openChannel(id)
                    onOpenPlaylist: id => tab.openPlaylist(id)
                }
            }

            // ---- channel page
            ChannelView {
                id: channelView
                page: channelPage
                onOpen: (id, list, index) => tab.openIn(id, list, index)
                onOpenChannel: id => tab.openChannel(id)
                onOpenPlaylist: id => tab.openPlaylist(id)
                onOpenShorts: (ids, at) => tab.openShorts(ids, at)
            }

            // ---- playlist page
            PlaylistView {
                id: playlistView
                page: playlistPage
                onOpenIn: (id, list, index) => tab.openIn(id, list, index)
                onOpenChannel: id => tab.openChannel(id)
            }

            // ---- Shorts: as the watch page
            Loader {
                id: shortsLoader
                active: tab.hadShorts
                sourceComponent: ShortsView { onOpenChannel: id => tab.openChannel(id) }
            }

            // ---- the account's lists: its subscriptions feed (newest first), history, playlists, one playlist, as a grid
            Item {
                WheelScroll { view: subsFlick }
                Flickable {
                    id: subsFlick
                    acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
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
                        text: tab.mineTitle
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
                        onOpen: (id, list, index) => tab.openIn(id, list, index)
                        onOpenChannel: id => tab.openChannel(id)
                        // the account's playlists can be private: they open here, from the TV client, not as a web page
                        onOpenPlaylist: id => tab.mineKind === "playlists" ? tab.openMine("playlist", id, subsList.playlistTitle(id)) : tab.openPlaylist(id)
                        onOpenShorts: (ids, at) => tab.openShorts(ids, at)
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
}
