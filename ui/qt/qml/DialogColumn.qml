// SPDX-License-Identifier: GPL-3.0-or-later
//
// The inside of a dialog that must fit the screen: `head` (title, tabs) and
// `foot` (refusal, buttons) stay put, and what is between them scrolls once
// the whole would be taller than `room`. The host sizes itself as
// implicitHeight + 2 * padding; `mover`, when given, is pulled up so a dialog
// that grew does not end under the bottom of the screen. A kiosk has no other
// way to reach what a window pushed off it.
import QtQuick
import Sonora

Item {
    id: frame
    default property alias content: bodyColumn.data
    property alias head: headColumn.data
    property alias foot: footColumn.data
    // What the dialog has to fit in; none (a bare test) leaves it unbounded.
    property Item room: null
    property Item mover: null
    property real padding: Theme.space3
    property real spacing: Theme.space2
    readonly property bool overflows: flick.contentHeight > flick.height + 0.5

    readonly property real headHeight: headColumn.height > 0 ? headColumn.height + spacing : 0
    readonly property real footHeight: footColumn.height > 0 ? footColumn.height + spacing : 0
    // A floor, so a very short window still shows some of the body to scroll.
    readonly property real bodyLimit: room !== null && room.height > 0
        ? Math.max(64, room.height - 2 * Theme.space3 - 2 * padding - headHeight - footHeight)
        : 100000

    implicitHeight: headHeight + flick.height + footHeight

    function toTop() { flick.contentY = 0 }
    function keepInside() {
        if (mover === null || room === null || room.height <= 0 || !visible) return
        const bottom = room.height - Theme.space3
        const tall = implicitHeight + 2 * padding
        if (mover.y + tall > bottom) mover.y = Math.max(0, bottom - tall)
    }
    // Deferred: the height is still settling while the handler runs.
    onImplicitHeightChanged: Qt.callLater(keepInside)
    Connections {
        target: frame.room
        function onHeightChanged() { Qt.callLater(frame.keepInside) }
    }
    onVisibleChanged: {
        if (!visible) return
        toTop()   // nothing of the last opening is kept
        Qt.callLater(keepInside)
    }

    Column {
        id: headColumn
        width: parent.width
        spacing: frame.spacing
    }
    Flickable {
        id: flick
        objectName: "dialogBody"
        y: frame.headHeight
        width: parent.width
        height: Math.min(bodyColumn.height, frame.bodyLimit)
        contentWidth: width
        contentHeight: bodyColumn.height
        clip: true
        interactive: frame.overflows
        boundsBehavior: Flickable.StopAtBounds
        // Content that shrank (another tab) must not leave the view past its end.
        onContentHeightChanged: returnToBounds()
        Column {
            id: bodyColumn
            width: flick.width
            spacing: frame.spacing
        }
    }
    // Says there is more, so a control out of sight is not mistaken for absent.
    Rectangle {
        objectName: "dialogScrollBar"
        visible: frame.overflows
        x: frame.width + 3
        y: flick.y + flick.visibleArea.yPosition * flick.height
        width: 3
        height: flick.visibleArea.heightRatio * flick.height
        radius: 1.5
        color: Theme.textTertiary
    }
    Column {
        id: footColumn
        y: flick.y + flick.height + (height > 0 ? frame.spacing : 0)
        width: parent.width
        spacing: frame.spacing
    }
}
