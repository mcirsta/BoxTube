import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import BoxTube

// Right end of the header. Logged out: "Sign in", which opens the sign-in panel with its two ways (in the browser, with
// a code). Signed in either way: the account's picture, with a menu (name; the way not used yet; Sign out; appearance).
// The account's lists are in the side menu.
Item {
    id: root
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
            width: 300
            padding: 0
            property int page: 0   // 0 the menu, 1 Appearance, 2 SponsorBlock
            onClosed: page = 0
            background: Rectangle { radius: 12; color: Theme.surface; border.color: Theme.border }
            contentItem: Column {
              AppearancePage { width: parent.width; visible: menu.page === 1; topPadding: 8; bottomPadding: 8; onBack: menu.page = 0; onChosen: menu.close() }
              SponsorBlockPage { width: parent.width; visible: menu.page === 2; topPadding: 8; bottomPadding: 8; onBack: menu.page = 0 }
              Column {
                width: parent.width
                visible: menu.page === 0
                RowLayout {
                    width: parent.width
                    height: 76
                    spacing: 12
                    Item { Layout.preferredWidth: 4 }
                    RoundedImage { Layout.preferredWidth: 40; Layout.preferredHeight: 40; radius: 20; url: Account.photo }
                    Column {
                        Layout.fillWidth: true
                        Label { width: parent.width; text: Account.name.length ? Account.name : "Signed in"; color: Theme.text; font.pixelSize: 16; font.weight: Font.Medium; elide: Text.ElideRight }
                        Label {
                            width: parent.width; color: Theme.secondary; font.pixelSize: 14; elide: Text.ElideRight
                            text: Account.signedIn ? Account.handle : Account.handle.length ? Account.handle + " · in the browser" : "in the browser"
                        }
                    }
                    Item { Layout.preferredWidth: 4 }
                }
                Rectangle { width: parent.width; height: 1; color: Theme.border }
                Item { width: 1; height: 8 }
                MenuEntry {
                    width: parent.width
                    visible: !Account.signedIn
                    glyph: "\uE8D7"
                    label: "Sign in with a code too (likes, subscribing, saving to playlists)"
                    onClicked: { menu.close(); Account.signIn(); panel.open() }
                }
                MenuEntry {
                    width: parent.width
                    visible: !Account.webSignedIn
                    glyph: "\uE774"
                    label: "Sign in in the browser too (your home's topics, your channels in the side menu)"
                    onClicked: { menu.close(); Account.signInWeb(); panel.open() }
                }
                MenuEntry { width: parent.width; glyph: "\uE7E8"; label: "Sign out"; onClicked: { menu.close(); Account.signOut() } }
                Item { width: 1; height: 8 }
                Rectangle { width: parent.width; height: 1; color: Theme.border }
                Item { width: 1; height: 8 }
                AppearanceEntry { width: parent.width; onClicked: menu.page = 1 }
                AudioOnlyChoice { width: parent.width; onChosen: menu.close() }
                SponsorBlockEntry { width: parent.width; onClicked: menu.page = 2 }
                DownloadChoices { width: parent.width; onChosen: menu.close() }
                StreamingChoices { width: parent.width; onChosen: menu.close() }
                SaveLogs { width: parent.width; onChosen: menu.close() }
                Item { width: 1; height: 8 }
              }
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
        height: wayText.implicitHeight
        hoverEnabled: true
        background: Rectangle { radius: 10; color: way.hovered ? Theme.tint : "transparent"; border.color: Theme.border }
        contentItem: Column {
            id: wayText
            leftPadding: 16; rightPadding: 16; topPadding: 14; bottomPadding: 14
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
        // Not by a click beside it while the browser is used (coming back to BoxTube would cancel the sign-in), nor
        // on the storage question (it would be answered unread).
        readonly property bool browserStep: Account.state === "browser" || Account.state === "reading"
        closePolicy: Qt.platform.os !== "windows" && (browserStep || Account.state === "storage") ? Popup.CloseOnEscape
                                                                                             : Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: if (Account.state !== "") Account.cancel()
        property bool choosing: false   // the storage question is shown (macOS and Linux, after a sign-in)
        Connections {
            target: Account
            function onAccountChanged() { if (Account.state === "") panel.close() }
            function onChanged() {
                if (Account.state === "storage") { panel.choosing = true; panel.open() }
                else if (panel.choosing) { panel.choosing = false; if (Account.state === "") panel.close() }
            }
        }
        background: Rectangle { radius: 12; color: Theme.surface }
        contentItem: Column {
            spacing: 16
            Label { text: Account.state === "storage" ? "You're signed in" : "Sign in to your YouTube account"; color: Theme.text; font.pixelSize: 22; font.weight: Font.Bold }
            Column {   // the two ways
                width: parent.width
                spacing: 12
                visible: Account.state === ""
                Label { width: parent.width; wrapMode: Text.Wrap; color: Theme.secondary; font.pixelSize: 14; text: "Your password is entered at Google, never in BoxTube. You can use both ways." }
                Way {
                    visible: !Account.webSignedIn
                    title: "In your browser"
                    detail: (Qt.platform.os === "linux" ? "Chrome, Chromium or Edge" : "Chrome or Edge") + " opens on Google's sign-in page. Your home then shows the topics you know from the website."
                    onClicked: Account.signInWeb()
                }
                Way {
                    visible: !Account.signedIn
                    title: "With a code"
                    detail: "You enter a code at Google on any phone or computer, as for the TV app. Gives likes, subscriptions, history and playlists."
                    onClicked: Account.signIn()
                }
            }
            Column {   // macOS and Linux, signed in: how to keep it
                width: parent.width
                spacing: 12
                visible: Account.state === "storage"
                Label { width: parent.width; wrapMode: Text.Wrap; color: Theme.secondary; font.pixelSize: 14; text: "How should BoxTube keep your sign-in on this " + (Qt.platform.os === "osx" ? "Mac?" : "computer?") }
                Way {
                    title: Qt.platform.os === "osx" ? "A. In the Keychain" : "A. Encrypted, with a key in your keyring"
                    detail: Qt.platform.os === "osx" ? "Encrypted. macOS may ask for your permission after a BoxTube update." : "KWallet or GNOME Keyring keeps the key. It may ask you to unlock it."
                    onClicked: Account.chooseStorage(true)
                }
                Way {
                    title: "B. In a private file"
                    detail: "Never asks. Not encrypted: other programs you run could read it."
                    onClicked: Account.chooseStorage(false)
                }
                Label { width: parent.width; visible: Account.error.length > 0; wrapMode: Text.Wrap; color: Theme.progress; font.pixelSize: 14; text: "That did not work: " + Account.error }
            }
            Column {   // the browser window is open, or just closed
                width: parent.width
                spacing: 16
                visible: panel.browserStep
                Label {
                    width: parent.width; wrapMode: Text.Wrap; color: Theme.text; font.pixelSize: 15
                    visible: Account.state === "browser"
                    text: "A browser window opened on Google's sign-in page. Sign in there, choose your YouTube profile if Google asks"
                          + (Qt.platform.os !== "windows" ? ". The window then closes by itself, within about 40 seconds. To go on at once, click \"I'm signed in\" or close it."
                                                      : ", then close that window.")
                }
                Label {
                    visible: Account.state === "browser"
                    width: parent.width; wrapMode: Text.Wrap; color: Theme.secondary; font.pixelSize: 13
                    text: "It uses a separate empty profile, deleted afterwards; your own browser profile is not touched."
                }
                Row {
                    spacing: 10
                    BusyIndicator { width: 24; height: 24; running: panel.visible && panel.browserStep }
                    Label { anchors.verticalCenter: parent.verticalCenter; color: Theme.secondary; font.pixelSize: 14; text: Account.state === "reading" ? "Finishing sign-in…" : Qt.platform.os !== "windows" ? "Waiting for you to sign in…" : "Waiting for the browser window to close…" }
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
                        text: Account.code; color: Theme.text; font.pixelSize: 32; font.weight: Font.Bold; font.letterSpacing: 3; font.family: Qt.platform.os === "osx" ? "Menlo" : Qt.platform.os === "windows" ? "Consolas" : "monospace"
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
                Button { text: "Cancel"; visible: Account.state !== "storage"; onClicked: panel.close() }
                Button { text: "I'm signed in"; visible: Account.state === "browser" && Qt.platform.os !== "windows"; onClicked: Account.finishWeb() }
            }
        }
    }
}
