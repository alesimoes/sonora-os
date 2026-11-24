// SPDX-License-Identifier: GPL-3.0-or-later
//
// Thin resize borders for the frameless desktop window (ADR-0250): each strip
// asks the compositor to resize (startSystemResize), so the window manager's
// own behaviour and snapping apply. Inert while maximized or full screen, and
// whenever the window has a frame (then the frame does it).
import QtQuick

Item {
    id: edges
    property bool active: false
    readonly property bool notAnOverlay: true  // borders, not a window: OverlayWatch
    readonly property int grip: 5
    readonly property var win: Window.window
    readonly property bool usable: active && win !== null
        && win.visibility !== Window.Maximized && win.visibility !== Window.FullScreen

    component Strip: MouseArea {
        property int side
        enabled: edges.usable
        hoverEnabled: true
        z: 1000
        onPressed: edges.win.startSystemResize(side)
    }

    Strip { side: Qt.TopEdge; cursorShape: Qt.SizeVerCursor
            anchors { left: parent.left; right: parent.right; top: parent.top }
            anchors.leftMargin: edges.grip; anchors.rightMargin: edges.grip; height: edges.grip }
    Strip { side: Qt.BottomEdge; cursorShape: Qt.SizeVerCursor
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            anchors.leftMargin: edges.grip; anchors.rightMargin: edges.grip; height: edges.grip }
    Strip { side: Qt.LeftEdge; cursorShape: Qt.SizeHorCursor
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            anchors.topMargin: edges.grip; anchors.bottomMargin: edges.grip; width: edges.grip }
    Strip { side: Qt.RightEdge; cursorShape: Qt.SizeHorCursor
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            anchors.topMargin: edges.grip; anchors.bottomMargin: edges.grip; width: edges.grip }
    Strip { side: Qt.TopEdge | Qt.LeftEdge; cursorShape: Qt.SizeFDiagCursor
            anchors { left: parent.left; top: parent.top } width: edges.grip; height: edges.grip }
    Strip { side: Qt.TopEdge | Qt.RightEdge; cursorShape: Qt.SizeBDiagCursor
            anchors { right: parent.right; top: parent.top } width: edges.grip; height: edges.grip }
    Strip { side: Qt.BottomEdge | Qt.LeftEdge; cursorShape: Qt.SizeBDiagCursor
            anchors { left: parent.left; bottom: parent.bottom } width: edges.grip; height: edges.grip }
    Strip { side: Qt.BottomEdge | Qt.RightEdge; cursorShape: Qt.SizeFDiagCursor
            anchors { right: parent.right; bottom: parent.bottom } width: edges.grip; height: edges.grip }
}
