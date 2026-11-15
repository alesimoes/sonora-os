// SPDX-License-Identifier: GPL-3.0-or-later
//
// Option/Alt-drag on the ruler sets the pre-roll (drag left) or post-roll
// (drag right) in seconds (ADR-0234). A plain click passes through. The
// amount is shown while dragging; the value is sent on release through the
// Transport window's own parser, so a refusal (past 60 s) is held there.
// The host binds `session`, a `RollDrag` as `maths`, and the scale.
import QtQuick

MouseArea {
    id: root
    property var session: null
    property var maths: null
    property real pixelsPerSecond: 100
    property real startX: 0
    property real dx: 0
    property bool dragging: false
    objectName: "rollDragArea"
    acceptedButtons: Qt.LeftButton
    // Only the Option/Alt press is ours; the rest goes on to the ruler.
    onPressed: function(m) {
        if (!(m.modifiers & Qt.AltModifier)) { m.accepted = false; return }
        startX = m.x; dx = 0; dragging = true
    }
    onPositionChanged: function(m) { if (dragging) dx = m.x - startX }
    onReleased: function(m) {
        if (!dragging) return
        dragging = false
        if (!session || !maths) return
        const t = maths.text(dx, pixelsPerSecond)
        if (t === "") return
        if (maths.side(dx) < 0) session.setPreRollText(t)
        else session.setPostRollText(t)
    }
    Rectangle {
        objectName: "rollDragLabel"
        visible: root.dragging && root.dx !== 0
        x: root.startX + Math.min(0, root.dx)
        width: Math.abs(root.dx)
        height: parent.height
        color: root.dx < 0 ? "#552d6cdf" : "#55df8f2d"
        Text {
            anchors.centerIn: parent
            color: "white"
            font.pixelSize: 10
            text: (root.dx < 0 ? "pre " : "post ") +
                  (root.maths ? root.maths.text(root.dx, root.pixelsPerSecond) : "") + " s"
        }
    }
}
