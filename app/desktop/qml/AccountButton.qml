import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import BoxTube

// Right end of the header. Logged out: "Sign in", which opens the sign-in panel with its two ways (in the browser, with
// a code). Signed in either way: the account's picture, with a menu (name, Subscriptions, History, Watch later, Liked
// videos, Playlists when signed in with a code; the way not used yet; Sign out).
Item {
    id: root
    signal openSubscriptions()
    signal openMine(string kind, string id, string title)   // history, playlists, a playlist (Watch later, Liked videos)
    readonly property bool anySignedIn: Account.signedIn || Account.webSignedIn
    implicitWidth: anySignedIn ? avatarButton.width : signInButton.implicitWidth
    implicitHeight: 40

    AbstractButton {
        id: signInButton
        visible: !root.anySignedIn
        anchors.verticalCenter: parent.verticalCenter
        height: 36
        leftPadding: 12
        rightPadding: 14
        hoverEnabled: true
        onClicked: { Account.cancel(); panel.open() }
        background: Rectangle { radius: 18; color: signInButton.hovered ? Theme.linkHover : "transparent"; border.color: Theme.border }
        contentItem: Row {
            spacing: 6
            Rectangle {   // a person: head and shoulders
                anchors.verticalCenter: parent.verticalCenter
                width: 24; height: 24; radius: 12
                color: "transparent"; border.color: Theme.link; border.width: 1.5
                Rectangle { x: 8; y: 4; width: 8; height: 8; radius: 4; color: Theme.link }
                Rectangle { x: 5; y: 14; width: 14; height: 6; radius: 3; color: Theme.link }
            }
            Label { anchors.verticalCenter: parent.verticalCenter; text: "Sign in"; color: Theme.link; font.pixelSize: 14; font.weight: Font.Medium }
        }
    }

    AbstractButton {
        id: avatarButton
        visible: root.anySignedIn
        anchors.verticalCenter: parent.verticalCenter
        width: 32
        height: 32
        onClicked: menu.opened ? menu.close() : menu.open()
        contentItem: Item {
            RoundedImage { anchors.fill: parent; radius: 16; url: Account.photo; visible: Account.photo.length > 0 }
            Rectangle {   // until the picture is known: the name's first letter
                anchors.fill: parent; radius: 16; color: "#5c6bc0"; visible: Account.photo.length === 0
                Label { anchors.centerIn: parent; text: Account.name ? Account.name.charAt(0).toUpperCase() : ""; color: "white"; font.pixelSize: 15; font.weight: Font.Medium }
            }
        }
        Popup {
            id: menu
            y: parent.height + 8
            x: parent.width - width
            width: 280
            padding: 0
            background: Rectangle { radius: 12; color: Theme.surface; border.color: Theme.border }
            contentItem: Column {
                RowLayout {
                    width: parent.width
                    height: 76
                    spacing: 12
                    Item { Layout.preferredWidth: 4 }
                    RoundedImage { Layout.preferredWidth: 40; Layout.preferredHeight: 40; radius: 20; url: Account.photo }
                    Column {
                        Layout.fillWidth: true
                        Label { width: parent.width; text: Account.signedIn ? Account.name : "Signed in"; color: Theme.text; font.pixelSize: 16; font.weight: Font.Medium; elide: Text.ElideRight }
                        Label {
                            width: parent.width; color: Theme.secondary; font.pixelSize: 14; elide: Text.ElideRight
                            text: Account.signedIn ? Account.handle : "in the browser"
                        }
                    }
                    Item { Layout.preferredWidth: 4 }
                }
                Rectangle { width: parent.width; height: 1; color: Theme.border }
                Repeater {
                    model: (Account.signedIn ? [ { label: "Subscriptions", act: "subs" }, { label: "History", act: "history" }, { label: "Watch later", act: "WL" },
                                                 { label: "Liked videos", act: "LL" }, { label: "Playlists", act: "playlists" } ]
                                             : [ { label: "Sign in with a code too (likes, subscriptions, history, playlists)", act: "code" } ])
                           .concat(Account.webSignedIn ? [] : [ { label: "Sign in in the browser too (your home's topics)", act: "web" } ])
                           .concat([ { label: "Sign out", act: "out" } ])
                    delegate: AbstractButton {
                        id: item
                        required property var modelData
                        width: parent.width
                        height: Math.max(40, itemLabel.implicitHeight + 16)
                        hoverEnabled: true
                        onClicked: {
                            menu.close()
                            const a = modelData.act
                            if (a === "code") { Account.signIn(); panel.open() }
                            else if (a === "web") { Account.signInWeb(); panel.open() }
                            else if (a === "subs") root.openSubscriptions()
                            else if (a === "history" || a === "playlists") root.openMine(a, "", "")
                            else if (a === "WL" || a === "LL") root.openMine("playlist", a, modelData.label)
                            else Account.signOut()
                        }
                        background: Rectangle { color: item.hovered ? Theme.tint : "transparent" }
                        contentItem: Label { id: itemLabel; leftPadding: 16; rightPadding: 16; text: item.modelData.label; color: Theme.text; font.pixelSize: 14; wrapMode: Text.Wrap; verticalAlignment: Text.AlignVCenter }
                    }
                }
                Item { width: 1; height: 8 }
            }
        }
    }

    // "Copy": puts a value on the clipboard (through a hidden text field, the way QML can reach it)
    component CopyButton: AbstractButton {
        id: cb
        property string value
        property bool done: false
        height: 32
        leftPadding: 12
        rightPadding: 12
        hoverEnabled: true
        onClicked: { clip.text = value; clip.selectAll(); clip.copy(); done = true; doneTimer.restart() }
        Timer { id: doneTimer; interval: 1500; onTriggered: cb.done = false }
        TextEdit { id: clip; visible: false }
        background: Rectangle { radius: 16; color: cb.hovered ? Theme.hover : Theme.tint }
        contentItem: Label { text: cb.done ? "Copied" : "Copy"; color: Theme.text; font.pixelSize: 13; font.weight: Font.Medium; verticalAlignment: Text.AlignVCenter }
    }

    // One way to sign in on the panel's first page.
    component Way: AbstractButton {
        id: way
        property string title
        property string detail
        width: parent.width
        height: wayText.implicitHeight + 28
        hoverEnabled: true
        background: Rectangle { radius: 10; color: way.hovered ? Theme.tint : "transparent"; border.color: Theme.border }
        contentItem: Column {
            id: wayText
            leftPadding: 16; rightPadding: 16
            spacing: 4
            Label { width: way.width - 32; text: way.title; color: Theme.text; font.pixelSize: 16; font.weight: Font.Medium; wrapMode: Text.Wrap }
            Label { width: way.width - 32; text: way.detail; color: Theme.secondary; font.pixelSize: 13; wrapMode: Text.Wrap }
        }
    }

    // The sign-in panel: first the two ways, then either the browser's progress or the address and the code, entered
    // by the person in their own browser.
    Popup {
        id: panel
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 480
        modal: true
        padding: 32
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: if (Account.state !== "") Account.cancel()
        Connections { target: Account; function onAccountChanged() { if (Account.state === "") panel.close() } }
        background: Rectangle { radius: 12; color: Theme.surface }
        contentItem: Column {
            spacing: 16
            Label { text: "Sign in to your YouTube account"; color: Theme.text; font.pixelSize: 22; font.weight: Font.Bold }
            Column {   // the two ways
                width: parent.width
                spacing: 12
                visible: Account.state === ""
                Label { width: parent.width; wrapMode: Text.Wrap; color: Theme.secondary; font.pixelSize: 14; text: "Your password is entered at Google, never in BoxTube. You can use both ways." }
                Way {
                    visible: !Account.webSignedIn
                    title: "In your browser"
                    detail: "Chrome or Edge opens on Google's sign-in page. Your home then shows the topics you know from the website."
                    onClicked: Account.signInWeb()
                }
                Way {
                    visible: !Account.signedIn
                    title: "With a code"
                    detail: "You enter a code at Google on any phone or computer, as for the TV app. Gives likes, subscriptions, history and playlists."
                    onClicked: Account.signIn()
                }
            }
            Column {   // the browser window is open
                width: parent.width
                spacing: 16
                visible: Account.state === "browser"
                Label {
                    width: parent.width; wrapMode: Text.Wrap; color: Theme.text; font.pixelSize: 15
                    text: "A browser window opened on Google's sign-in page. Sign in there, choose your YouTube profile if Google asks, then close that window."
                }
                Label {
                    width: parent.width; wrapMode: Text.Wrap; color: Theme.secondary; font.pixelSize: 13
                    text: "It uses a separate empty profile, deleted afterwards; your own browser profile is not touched."
                }
                Row {
                    spacing: 10
                    BusyIndicator { width: 24; height: 24; running: panel.visible && Account.state === "browser" }
                    Label { anchors.verticalCenter: parent.verticalCenter; color: Theme.secondary; font.pixelSize: 14; text: "Waiting for the browser window to close…" }
                }
            }
            Label {
                width: parent.width
                visible: Account.state === "starting" || Account.state === "waiting"
                wrapMode: Text.Wrap
                color: Theme.secondary
                font.pixelSize: 14
                text: "Your password is entered at Google, never in BoxTube. Google names the app \"YouTube on TV\", because BoxTube signs in the way the TV app does."
            }
            Column {
                width: parent.width
                spacing: 16
                visible: Account.state === "waiting"
                Label { width: parent.width; wrapMode: Text.Wrap; color: Theme.text; font.pixelSize: 15; text: "1. On your phone or computer, go to" }
                Row {
                    spacing: 12
                    Label {   // opens the address in the default browser
                        id: urlLink
                        anchors.verticalCenter: parent.verticalCenter
                        text: Account.url; color: Theme.link; font.pixelSize: 18; font.weight: Font.Medium
                        font.underline: urlArea.containsMouse
                        MouseArea {
                            id: urlArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Qt.openUrlExternally(Account.url)
                        }
                    }
                    CopyButton { anchors.verticalCenter: parent.verticalCenter; value: Account.url }
                }
                Label { color: Theme.text; font.pixelSize: 15; text: "2. Enter this code" }
                Row {
                spacing: 12
                Rectangle {
                    width: codeText.implicitWidth + 40
                    height: 64
                    radius: 8
                    color: Theme.tint
                    TextEdit {
                        id: codeText
                        anchors.centerIn: parent
                        readOnly: true; selectByMouse: true
                        text: Account.code; color: Theme.text; font.pixelSize: 32; font.weight: Font.Bold; font.letterSpacing: 3; font.family: "Consolas"
                    }
                }
                CopyButton { anchors.verticalCenter: parent.verticalCenter; value: Account.code }
                }
                Row {
                    spacing: 10
                    BusyIndicator { width: 24; height: 24; running: panel.visible && Account.state === "waiting" }
                    Label { anchors.verticalCenter: parent.verticalCenter; color: Theme.secondary; font.pixelSize: 14; text: "Waiting for you to allow access…" }
                }
            }
            BusyIndicator { visible: Account.state === "starting"; running: visible }
            Label {
                width: parent.width
                visible: Account.state === "error"
                wrapMode: Text.Wrap
                color: Theme.progress
                font.pixelSize: 14
                text: "Sign-in failed: " + Account.error
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                Button { text: "Back"; visible: Account.state === "error"; onClicked: Account.cancel() }
                Button { text: "Cancel"; onClicked: panel.close() }
            }
        }
    }
}
