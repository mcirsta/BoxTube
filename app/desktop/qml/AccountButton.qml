import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import BoxTube

// Right end of the header. Logged out: "Sign in", which opens the code panel. Signed in: the account's picture,
// with a menu (name, Subscriptions, Sign out).
Item {
    id: root
    signal openSubscriptions()
    implicitWidth: Account.signedIn ? avatarButton.width : signInButton.implicitWidth
    implicitHeight: 40

    AbstractButton {
        id: signInButton
        visible: !Account.signedIn
        anchors.verticalCenter: parent.verticalCenter
        height: 36
        leftPadding: 12
        rightPadding: 14
        hoverEnabled: true
        onClicked: { Account.signIn(); panel.open() }
        background: Rectangle { radius: 18; color: signInButton.hovered ? "#def1ff" : "transparent"; border.color: Theme.border }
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
        visible: Account.signedIn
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
            background: Rectangle { radius: 12; color: Theme.background; border.color: Theme.border }
            contentItem: Column {
                RowLayout {
                    width: parent.width
                    height: 76
                    spacing: 12
                    Item { Layout.preferredWidth: 4 }
                    RoundedImage { Layout.preferredWidth: 40; Layout.preferredHeight: 40; radius: 20; url: Account.photo }
                    Column {
                        Layout.fillWidth: true
                        Label { width: parent.width; text: Account.name; color: Theme.text; font.pixelSize: 16; font.weight: Font.Medium; elide: Text.ElideRight }
                        Label { width: parent.width; text: Account.handle; color: Theme.secondary; font.pixelSize: 14; elide: Text.ElideRight }
                    }
                    Item { Layout.preferredWidth: 4 }
                }
                Rectangle { width: parent.width; height: 1; color: Theme.border }
                Repeater {
                    model: [ { label: "Subscriptions", act: "subs" }, { label: "Sign out", act: "out" } ]
                    delegate: AbstractButton {
                        id: item
                        required property var modelData
                        width: parent.width
                        height: 40
                        hoverEnabled: true
                        onClicked: {
                            menu.close()
                            if (modelData.act === "subs") root.openSubscriptions()
                            else Account.signOut()
                        }
                        background: Rectangle { color: item.hovered ? Theme.tint : "transparent" }
                        contentItem: Label { leftPadding: 16; text: item.modelData.label; color: Theme.text; font.pixelSize: 14; verticalAlignment: Text.AlignVCenter }
                    }
                }
                Item { width: 1; height: 8 }
            }
        }
    }

    // The sign-in panel: the address and the code, entered by the person in their own browser.
    Popup {
        id: panel
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 480
        modal: true
        padding: 32
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: if (!Account.signedIn) Account.cancel()
        Connections { target: Account; function onAccountChanged() { if (Account.signedIn) panel.close() } }
        background: Rectangle { radius: 12; color: Theme.background }
        contentItem: Column {
            spacing: 16
            Label { text: "Sign in to your YouTube account"; color: Theme.text; font.pixelSize: 22; font.weight: Font.Bold }
            Label {
                width: parent.width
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
                TextEdit {   // selectable, so it can be copied
                    readOnly: true; selectByMouse: true
                    text: Account.url; color: Theme.link; font.pixelSize: 18; font.weight: Font.Medium
                }
                Label { color: Theme.text; font.pixelSize: 15; text: "2. Enter this code" }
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
                Button { text: "Try again"; visible: Account.state === "error"; onClicked: Account.signIn() }
                Button { text: "Cancel"; onClicked: panel.close() }
            }
        }
    }
}
