// SPDX-License-Identifier: GPL-3.0-or-later
//
// Resize borders for a sheet drawn inside the shell's window (a panel, not a
// top-level window, so WindowEdges' startSystemResize does not apply): each
// edge and corner drags the sheet's own rectangle, never smaller than the
// minimum and never past its parent. The grips only propose; the owner
// stores the rectangle (`resized`) and lays the sheet out from it, so the
// size outlives a close and reopen. Measured in scene coordinates from the
// press, because the grip moves with the edge it drags.
import QtQuick
import Sonora

Item {
    id: grips
    property Item sheet: parent
    property real minWidth: 320
    property real minHeight: 200
    readonly property int grip: 6
    signal resized(real x, real y, real w, real h)
    anchors.fill: parent
    z: 100

    function clampRange(v, lo, hi) { return Math.max(lo, Math.min(hi, v)) }

    component Grip: MouseArea {
        id: g
        property bool leftEdge: false
        property bool rightEdge: false
        property bool topEdge: false
        property bool bottomEdge: false
        property real px: 0
        property real py: 0
        property rect start: Qt.rect(0, 0, 0, 0)
        hoverEnabled: true
        preventStealing: true
        onPressed: (m) => {
            const p = mapToItem(null, m.x, m.y)
            px = p.x
            py = p.y
            start = Qt.rect(grips.sheet.x, grips.sheet.y, grips.sheet.width, grips.sheet.height)
        }
        onPositionChanged: (m) => {
            if (!pressed) return
            const p = mapToItem(null, m.x, m.y)
            const box = grips.sheet.parent
            const minW = Math.min(grips.minWidth, box.width)
            const minH = Math.min(grips.minHeight, box.height)
            let x = start.x, y = start.y, w = start.width, h = start.height
            if (rightEdge) w = grips.clampRange(start.width + p.x - px, minW, box.width - start.x)
            if (bottomEdge) h = grips.clampRange(start.height + p.y - py, minH, box.height - start.y)
            if (leftEdge) {
                x = grips.clampRange(start.x + p.x - px, 0, Math.max(0, start.x + start.width - minW))
                w = start.x + start.width - x
            }
            if (topEdge) {
                y = grips.clampRange(start.y + p.y - py, 0, Math.max(0, start.y + start.height - minH))
                h = start.y + start.height - y
            }
            grips.resized(x, y, w, h)
        }
    }

    Grip { objectName: "sheetGripTop"; topEdge: true; cursorShape: Qt.SizeVerCursor
           anchors { left: parent.left; right: parent.right; top: parent.top }
           anchors.leftMargin: grips.grip; anchors.rightMargin: grips.grip; height: grips.grip }
    Grip { objectName: "sheetGripBottom"; bottomEdge: true; cursorShape: Qt.SizeVerCursor
           anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
           anchors.leftMargin: grips.grip; anchors.rightMargin: grips.grip; height: grips.grip }
    Grip { objectName: "sheetGripLeft"; leftEdge: true; cursorShape: Qt.SizeHorCursor
           anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
           anchors.topMargin: grips.grip; anchors.bottomMargin: grips.grip; width: grips.grip }
    Grip { objectName: "sheetGripRight"; rightEdge: true; cursorShape: Qt.SizeHorCursor
           anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
           anchors.topMargin: grips.grip; anchors.bottomMargin: grips.grip; width: grips.grip }
    Grip { objectName: "sheetGripTopLeft"; topEdge: true; leftEdge: true; cursorShape: Qt.SizeFDiagCursor
           anchors { left: parent.left; top: parent.top } width: grips.grip; height: grips.grip }
    Grip { objectName: "sheetGripTopRight"; topEdge: true; rightEdge: true; cursorShape: Qt.SizeBDiagCursor
           anchors { right: parent.right; top: parent.top } width: grips.grip; height: grips.grip }
    Grip { objectName: "sheetGripBottomLeft"; bottomEdge: true; leftEdge: true; cursorShape: Qt.SizeBDiagCursor
           anchors { left: parent.left; bottom: parent.bottom } width: grips.grip; height: grips.grip }
    // The corner the hand goes to first: larger than the others, and marked.
    Grip { objectName: "sheetGripCorner"; bottomEdge: true; rightEdge: true; cursorShape: Qt.SizeFDiagCursor
           anchors { right: parent.right; bottom: parent.bottom } width: 3 * grips.grip; height: 3 * grips.grip
        Repeater {
            model: 3
            Rectangle {
                required property int index
                x: parent.width - 4 - (index + 1) * 4
                y: parent.height - 4
                width: 2
                height: 2
                color: Theme.textTertiary
            }
        }
    }
}
