import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// The side menu, as on the website: Home; signed in, Subscriptions and the account's lists (History, Playlists, Watch
// later, Liked videos); with a web sign-in, the channels the account follows (seven, then "Show more"), a dot on those
// with new videos.
Item {
    id: root
    property string current   // the open page's entry: home, subscriptions, history, playlists, WL, LL, or a channel's id
    signal openHome()
    signal openMine(string kind, string id, string title)
    signal openChannel(string id)
    readonly property bool anySignedIn: Account.signedIn || Account.webSignedIn
    property bool allChannels: false
    implicitWidth: 240

    // one line: an icon or a channel's picture, and the name
    component Entry: AbstractButton {
        id: entry
        property string glyph
        property string photo
        property string label
        property string key
        property bool fresh
        width: list.width
        height: 40
        hoverEnabled: true
        readonly property bool selected: key.length > 0 && key === root.current
        background: Rectangle { radius: 10; color: entry.selected ? Theme.tint : entry.hovered ? Theme.hover : "transparent" }
        contentItem: Item {
            Glyph { id: icon; x: 12; width: 24; anchors.verticalCenter: parent.verticalCenter; code: entry.glyph; visible: entry.photo.length === 0 }
            RoundedImage { x: 12; width: 24; height: 24; radius: 12; anchors.verticalCenter: parent.verticalCenter; url: entry.photo; visible: entry.photo.length > 0 }
            Label {
                anchors.left: parent.left; anchors.leftMargin: 60
                anchors.right: dot.left; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: entry.label; color: Theme.text; font.pixelSize: 14; elide: Text.ElideRight
                font.weight: entry.selected ? Font.Medium : Font.Normal
            }
            Rectangle {   // new videos
                id: dot
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                width: entry.fresh ? 6 : 0; height: 6; radius: 3; color: Theme.link
            }
        }
    }
    component Divider: Item {
        width: list.width; height: 25
        Rectangle { y: 12; x: 12; width: parent.width - 24; height: 1; color: Theme.border }
    }
    component Heading: Label {
        width: list.width; height: 40; leftPadding: 12
        verticalAlignment: Text.AlignVCenter
        color: Theme.text; font.pixelSize: 16; font.weight: Font.Medium
    }

    WheelScroll { view: flick }
    Flickable {
        id: flick
        acceptedButtons: Qt.NoButton   // not dragged with the mouse (WheelScroll.qml)
        anchors.fill: parent
        contentHeight: list.implicitHeight + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { }
        Column {
            id: list
            x: 12
            y: 12
            width: root.width - 24
            Entry { glyph: ""; label: "Home"; key: "home"; onClicked: root.openHome() }
            Entry { glyph: ""; label: "Subscriptions"; key: "subscriptions"; visible: root.anySignedIn; onClicked: root.openMine("subscriptions", "", "") }
            Divider { visible: root.anySignedIn }
            Heading { text: "You"; visible: root.anySignedIn }
            Entry { glyph: ""; label: "History"; key: "history"; visible: root.anySignedIn; onClicked: root.openMine("history", "", "") }
            Entry { glyph: ""; label: "Playlists"; key: "playlists"; visible: root.anySignedIn; onClicked: root.openMine("playlists", "", "") }
            Entry { glyph: ""; label: "Watch later"; key: "WL"; visible: root.anySignedIn; onClicked: root.openMine("playlist", "WL", label) }
            Entry { glyph: ""; label: "Liked videos"; key: "LL"; visible: root.anySignedIn; onClicked: root.openMine("playlist", "LL", label) }
            Divider { visible: Account.channels.length > 0 }
            Heading { text: "Subscriptions"; visible: Account.channels.length > 0 }
            Repeater {
                model: root.allChannels ? Account.channels : Account.channels.slice(0, 7)
                delegate: Entry {
                    required property var modelData
                    photo: modelData.photo
                    label: modelData.name
                    key: modelData.id
                    fresh: modelData.fresh
                    onClicked: root.openChannel(modelData.id)
                }
            }
            Entry {
                visible: Account.channels.length > 7
                glyph: root.allChannels ? "" : ""
                label: root.allChannels ? "Show fewer" : "Show " + (Account.channels.length - 7) + " more"
                onClicked: root.allChannels = !root.allChannels
            }
        }
    }
}
