// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lower edge of a track's header in the Edit window: drag it to give the
// row any height between mini and extreme (the model clamps; the regions,
// lanes and grid of the row follow, as they read the same row geometry),
// double-click it for medium, right-click it for the named heights. As Pro
// Tools sizes a track by the lower edge of its name area.
import QtQuick
import Sonora

MouseArea {
    id: edge
    // TrackViewModel, or null where it is not wired: the edge is then inert.
    property var views: null
    property int track: 0
    // The row's height when the drag began, and what it is asked to be.
    property real rowHeight: 0
    signal menuRequested(real x, real y)

    readonly property bool sizing: pressed && pressedButtons === Qt.LeftButton
    property real startY: 0
    property real startHeight: 0

    height: 5
    hoverEnabled: true
    enabled: views !== null
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    cursorShape: Qt.SizeVerCursor
    preventStealing: true

    onPressed: (m) => {
        if (m.button !== Qt.LeftButton) return
        startY = mapToItem(null, 0, m.y).y
        startHeight = rowHeight
    }
    onPositionChanged: (m) => {
        if (!sizing) return
        views.dragHeight(track, startHeight + mapToItem(null, 0, m.y).y - startY)
    }
    onClicked: (m) => {
        if (m.button !== Qt.RightButton) return
        const p = mapToItem(null, m.x, m.y)
        edge.menuRequested(p.x, p.y)
    }
    onDoubleClicked: (m) => { if (m.button === Qt.LeftButton) views.setHeightHeld(track, "medium") }

    // The edge shows itself under the pointer and in the hand.
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 2
        visible: edge.containsMouse || edge.sizing
        color: Theme.accent
    }
    Tip {
        text: "Drag: track height. Double-click: medium. Right-click: heights"
        shown: edge.containsMouse && !edge.sizing
        delay: 900
    }
}
