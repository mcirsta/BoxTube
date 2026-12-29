import QtQuick

// Mouse wheel scrolling for a page, as a browser does it: a notch moves Windows' "lines per notch" (3 by default) at
// a third of 100 units per line (Qt's units are already scaled: 150 screen pixels a notch at 150%, as in Chrome), in a
// short glide; a notch during the glide moves its goal further, so a fast spin covers ground. Qt's own Flickable step
// was 70 units, notch after notch. Touchpads and fine-grained wheels (pixel distances or fractions of a notch) move at once.
// The pages take no mouse button (acceptedButtons), as in a browser: held and pulled, they do not follow the mouse, which
// they also did with no button held once a release was lost. Touch still pulls them; the sideways rows keep the mouse too.
// Lies over the page (a sibling, drawn above it); clicks, hovering, Ctrl+wheel and sideways wheels pass through.
MouseArea {
    id: root
    required property Flickable view
    anchors.fill: view
    z: 1
    acceptedButtons: Qt.NoButton
    // A MouseArea has the arrow pointer of its own; lying over the whole page, it hid every pointer the page sets
    // (the hand over cards and channel names). Unset, the page's own pointers show.
    cursorShape: undefined
    readonly property real line: 100 / 3
    property real goal: 0
    property var passOver: []   // parts that scroll by themselves (the watch page's playlist): their wheel turns go to them

    function clamp(y) { return Math.max(view.originY, Math.min(view.originY + view.contentHeight - view.height, y)) }

    onWheel: wheel => {
        for (const p of passOver) {
            if (!p || !p.visible) continue
            const q = p.mapFromItem(root, wheel.x, wheel.y)
            if (q.x >= 0 && q.y >= 0 && q.x < p.width && q.y < p.height) { wheel.accepted = false; return }
        }
        if (wheel.angleDelta.y === 0 || wheel.modifiers & Qt.ControlModifier) { wheel.accepted = false; return }
        if (wheel.pixelDelta.y !== 0) {   // a touchpad that gives distances: follow it exactly
            glide.stop()
            view.contentY = clamp(view.contentY - wheel.pixelDelta.y)
            return
        }
        const d = -wheel.angleDelta.y / 120 * Qt.styleHints.wheelScrollLines * line
        const from = glide.running ? goal : view.contentY
        goal = clamp(from + d)
        if (Math.abs(wheel.angleDelta.y) < 120) { glide.stop(); view.contentY = goal; return }
        glide.stop()
        glide.from = view.contentY
        glide.to = goal
        glide.start()
    }

    NumberAnimation { id: glide; target: root.view; property: "contentY"; duration: 120; easing.type: Easing.OutCubic }
}
