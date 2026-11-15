// SPDX-License-Identifier: GPL-3.0-or-later
//
// NUDGE value beside GRID (ADR-0149). Shows the value under a caption; a
// click runs nudge.value.next. Kept narrow so the Edit toolbar still fits
// 1280 px with the session name whole. `label` and `onCycle` are bound by
// the toolbar.
import QtQuick

Rectangle {
    id: root
    property string label: "GRID"
    signal cycle()
    implicitWidth: 50
    implicitHeight: 24
    width: implicitWidth
    height: implicitHeight
    radius: 3
    color: "#2b2f36"
    border.color: "#4a505a"
    Column {
        anchors.centerIn: parent
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: "NUDGE"; color: "#8d95a3"; font.pixelSize: 8 }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: root.label; color: "#e6e9ef"; font.pixelSize: 11; font.bold: true }
    }
    MouseArea { anchors.fill: parent; onClicked: root.cycle() }
}
