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
    // The tabs: each a BrowserTab (its page, Back history, lists, player); the header and the side menu act on the
    // one shown. tabs: the tab objects in strip order; tab: the one shown.
    ListModel { id: tabModel }
    property var tabs: []
    property int current: 0
    property var tab: null
    property var closedTab: null   // the last tab closed, as BrowserTab.describe() gives it (Ctrl+Shift+T)
    readonly property bool anySignedIn: Account.signedIn || Account.webSignedIn
    // the side menu: shown or not on most pages (kept between runs); on the watch and Shorts pages hidden until asked for
    Settings { id: sideSetting; category: "sidebar"; property bool open: true }
    readonly property bool sideShown: tab ? (tab.playerPage ? tab.sideOnPlayer : sideSetting.open) : false
    function toggleSide() { if (!tab) return; if (tab.playerPage) tab.sideOnPlayer = !tab.sideOnPlayer; else sideSetting.open = !sideSetting.open }

    function activate(i) {
        if (i < 0 || i >= tabs.length) return
        current = i
        const t = tabs[i]
        if (t === tab) return
        if (tab) tab.setShown(false)
        behind = 0
        tab = t
        t.setShown(true)
        searchBar.text = t.query
    }
    // a new tab: after the last (Ctrl+T, +) or right after this one (opened from a page), shown at once or behind
    property int behind: 0   // tabs opened behind the one shown since it was shown: the next goes after them
    function newTab(pending, afterCurrent, show) {
        const at = afterCurrent ? Math.min(current + 1 + behind++, tabModel.count) : tabModel.count
        tabModel.insert(at, { spec: JSON.stringify(pending || { kind: "home" }) })
        if (at <= current && tab) current++
        // shown once the tab exists and has its place and size: a tab loading while it is being made gets a
        // player without a size
        if (show) Qt.callLater(() => activate(at))
    }
    function closeTab(i) {
        if (i < 0 || i >= tabs.length) return
        closedTab = tabs[i].describe()
        if (tabs.length === 1) newTab(null, false, false)   // the last tab leaves a home tab
        const wasShown = tabs[i] === tab
        if (wasShown) { tab.setShown(false); tab = null }
        tabModel.remove(i)
        if (i < current || current >= tabs.length) current = Math.max(0, current - 1)
        if (wasShown) activate(current)
    }
    function reopenClosed() { if (closedTab) { newTab(closedTab, true, true); closedTab = null } }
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
    // The tabs of the last run: what each loads, with its title and icon (BrowserTab.describe), and which was shown.
    Settings { id: session; category: "tabs"; property string list: "[]"; property int current: 0 }
    function saveTabs() {
        session.list = JSON.stringify(tabs.map(t => {
            const d = t.describe()
            if (d.kind === "watch") d.paused = true   // a video comes back where it was, paused
            return d
        }))
        session.current = current
    }
    // They come back as tabs to load when first shown: only the one shown loads. A link the app was started with
    // opens in a tab of its own, shown.
    function restoreTabs() {
        let saved = []
        try { saved = JSON.parse(session.list) } catch (e) {}
        if (!Array.isArray(saved)) saved = []
        for (const d of saved) newTab(d, false, false)
        if (initialLink) newTab({ kind: "link", link: initialLink }, false, false)
        else if (saved.length === 0) newTab(null, false, false)
        const show = initialLink ? tabModel.count - 1 : Math.max(0, Math.min(session.current, tabModel.count - 1))
        Qt.callLater(() => activate(show))   // once the tabs exist and have their size
    }
    function restorePlacement() {
        const on = Qt.application.screens.some(s => placement.x >= s.virtualX - 50 && placement.x < s.virtualX + s.width - 100
                                                  && placement.y >= s.virtualY - 50 && placement.y < s.virtualY + s.height - 100)
        const there = placement.x !== -1 && on
        if (WindowFrame.active && there) WindowFrame.place(placement.x, placement.y, placement.width, placement.height)
        else {
            width = placement.width; height = placement.height
            if (there) { x = placement.x; y = placement.y }
        }
        if (placement.maximized) showMaximized()
    }
    onClosing: {
        saveTabs()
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
    title: tab && tab.title ? tab.title + " - BoxTube" : "BoxTube"

    Component.onCompleted: {
        WindowFrame.attach(window)   // Windows: no system title bar, the tab strip is the title bar
        restorePlacement()
        restoreTabs()
    }

    Shortcut { sequences: [StandardKey.Back, "Alt+Left"]; onActivated: if (tab) tab.back() }
    Shortcut { sequence: "Ctrl+T"; onActivated: newTab(null, false, true) }
    Shortcut { sequences: ["Ctrl+W", "Ctrl+F4"]; onActivated: closeTab(current) }
    // Meta is the Control key on macOS, where Ctrl stands for Command (and Command+Tab is the system's)
    Shortcut { sequences: ["Ctrl+Tab", "Meta+Tab"]; onActivated: activate((current + 1) % tabs.length) }
    Shortcut { sequences: ["Ctrl+Shift+Tab", "Ctrl+Backtab", "Meta+Shift+Tab", "Meta+Backtab"]; onActivated: activate((current + tabs.length - 1) % tabs.length) }
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: reopenClosed() }
    Shortcut { sequences: [StandardKey.MoveToNextPage]; onActivated: if (tab) tab.scrollPage(1) }
    Shortcut { sequences: [StandardKey.MoveToPreviousPage]; onActivated: if (tab) tab.scrollPage(-1) }

    header: Column {
      TabStrip {
        width: parent.width
        tabs: window.tabs
        current: window.current
        onActivated: i => window.activate(i)
        onClosed: i => window.closeTab(i)
        onAdded: window.newTab(null, false, true)
      }
      Rectangle {
        width: parent.width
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
                visible: !!window.tab && (window.tab.history.length > 0 || window.tab.page !== "home")
                onClicked: window.tab.history.length > 0 ? window.tab.back() : window.tab.goHome()
                background: Rectangle { radius: 20; color: parent.hovered ? Theme.hover : "transparent" }
                contentItem: Image {   // an arrow inside a ring
                    source: Theme.dark ? "qrc:/ui/back-dark.svg" : "qrc:/ui/back-light.svg"
                    sourceSize: Qt.size(28, 28)
                    fillMode: Image.Pad
                }
                hoverEnabled: true
            }
            AbstractButton {   // logo and name: the home page
                onClicked: window.tab.goHome()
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
                onSubmitted: text => window.tab.submit(text)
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
                            SaveLogs { width: 300; onChosen: moreMenu.close() }
                        }
                    }
                }
            }
            AccountButton {
                Layout.preferredWidth: Math.max(implicitWidth, 32)
            }
        }
      }
    }

    // mouse "back" button, as in a browser
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.BackButton
        cursorShape: undefined   // over the whole window: its own arrow would hide every pointer beneath (the hand on cards)
        onClicked: if (window.tab) window.tab.back()
        z: 10
    }

    Sidebar {
        id: sidebar
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        visible: window.sideShown
        current: window.tab ? window.tab.sideCurrent : ""
        onOpenHome: window.tab.goHome()
        onOpenMine: (kind, id, title) => window.tab.openMine(kind, id, title)
        onOpenChannel: id => window.tab.openChannel(id)
    }

    StackLayout {   // the tabs; one shown
        anchors.left: sidebar.visible ? sidebar.right : parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        currentIndex: window.current
        Repeater {
            model: tabModel
            delegate: BrowserTab {
                required property string spec
                pending: JSON.parse(spec)
                onNewTabWanted: s => window.newTab(s, true, false)
            }
            onItemAdded: (i, item) => {
                const t = window.tabs.slice(); t.splice(i, 0, item); window.tabs = t
            }
            onItemRemoved: (i, item) => { const t = window.tabs.slice(); t.splice(i, 1); window.tabs = t }
        }
    }
}
