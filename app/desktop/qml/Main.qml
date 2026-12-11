import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import BoxTube

// youtube.com's pages in a native window: home, search results, watch page. Lists come from the web client, logged out.
ApplicationWindow {
    id: window
    property string initialLink
    property string page: "home"   // home | search | watch | channel
    property var history: []
    width: 1400
    height: 900
    visible: true
    color: Theme.background
    title: page === "watch" && watchPage.title ? watchPage.title + " - BoxTube"
         : page === "channel" && channelPage.title ? channelPage.title + " - BoxTube" : "BoxTube"

    function show(p) {
        if (p === page) return
        if (page === "watch") watchView.player.stop()
        history.push(page)
        page = p
    }
    function back() {
        if (history.length === 0) return
        if (page === "watch") { watchView.player.stop(); watchPage.clear() }
        page = history.pop()
        if (page === "watch" && watchPage.videoId) watchView.player.open(watchPage.videoId)   // the player stopped on leaving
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
    function submit(text) {
        if (watchView.player.isLink(text)) { openLink(text); return }
        if (text.trim().length === 0) return
        show("search")
        results.positionViewAtBeginning()
        searchList.search(text)
    }
    function goHome() {
        searchBar.text = ""
        show("home")
        homeList.home()
    }

    Component.onCompleted: {
        homeList.home()
        if (initialLink) openLink(initialLink)
    }

    VideoList { id: homeList }
    VideoList { id: searchList }
    WatchPage { id: watchPage }
    ChannelPage { id: channelPage }

    Shortcut { sequences: [StandardKey.Back, "Alt+Left"]; onActivated: back() }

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
            AbstractButton {
                onClicked: goHome()
                contentItem: Label {
                    text: "BoxTube"
                    color: Theme.text
                    font.pixelSize: 20
                    font.weight: Font.Bold
                    font.letterSpacing: -0.5
                }
            }
            Item { Layout.fillWidth: true }
            SearchBar {
                id: searchBar
                Layout.preferredWidth: Math.min(640, window.width * 0.5)
                onSubmitted: text => submit(text)
            }
            Item { Layout.fillWidth: true }
            Item { Layout.preferredWidth: 120 }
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
        currentIndex: window.page === "home" ? 0 : window.page === "search" ? 1 : window.page === "watch" ? 2 : 3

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
                    onClicked: if (!selected) { grid.positionViewAtBeginning(); homeList.openChip(index) }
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
            GridView {
                id: grid
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.top: chipBar.bottom
                anchors.leftMargin: 24
                anchors.topMargin: 24
                clip: true
                model: homeList
                readonly property int columns: Math.max(1, Math.min(5, Math.floor((width - 24) / 340)))
                cellWidth: Math.floor((width - 24) / columns)
                cellHeight: (cellWidth - 16) * 9 / 16 + 140
                ScrollBar.vertical: ScrollBar {}
                onContentYChanged: if (contentY + height > contentHeight - 800) homeList.loadMore()
                delegate: VideoCard {
                    width: grid.cellWidth - 16
                    height: grid.cellHeight
                    onOpen: id => openVideo(id)
                    onOpenChannel: id => window.openChannel(id)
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
            ListView {
                id: results
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.topMargin: 16
                width: rowWidth
                clip: true
                spacing: 16
                readonly property int rowWidth: Math.min(1096, parent.width - 48)
                model: searchList
                ScrollBar.vertical: ScrollBar {   // at the window's edge, not the column's
                    parent: results.parent
                    anchors.top: results.top
                    anchors.bottom: results.bottom
                    anchors.right: parent.right
                }
                onContentYChanged: if (contentY + height > contentHeight - 800) searchList.loadMore()
                delegate: SearchRow {
                    width: results.rowWidth
                    onOpen: id => openVideo(id)
                    onOpenChannel: id => window.openChannel(id)
                }
                footer: Item {
                    width: results.rowWidth
                    height: 64
                    BusyIndicator { anchors.centerIn: parent; running: searchList.busy && searchList.count > 0 }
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
            onOpen: id => openVideo(id)
            onOpenChannel: id => window.openChannel(id)
        }

        // ---- channel page
        ChannelView {
            id: channelView
            page: channelPage
            onOpen: id => openVideo(id)
            onOpenChannel: id => window.openChannel(id)
        }
    }
}
