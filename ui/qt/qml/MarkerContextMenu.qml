// SPDX-License-Identifier: GPL-3.0-or-later
//
// A marker's right-click menu on the Markers ruler. Opening it selects
// nothing, so "from selection" reads the range the operator made in a track.
import QtQuick
import Sonora

Rectangle {
    id: menu
    property var shell: null
    property var session: null
    property string marker: ""
    onVisibleChanged: if (shell !== null) shell.setTextEntry(visible)

    function openAt(id, x, y) {
        marker = id
        menu.x = Math.max(Theme.space1, Math.min(x, parent.width - width - Theme.space2))
        menu.y = Math.max(Theme.space1, Math.min(y, parent.height - height - Theme.space2))
        visible = true
        forceActiveFocus()  // so Escape closes it
    }
    function pick(key) {
        visible = false
        if (key === "select") session.selectMarker(marker)
        else if (key === "delete") session.deleteMarker(marker)
        else session.setMarkerFromSelection(marker, key !== "end", key !== "start")
    }

    objectName: "markerContextMenu"
    visible: false
    width: 230
    height: rows.implicitHeight + 2 * Theme.space1
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    Keys.onEscapePressed: visible = false

    Column {
        id: rows
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space1 }
        spacing: 2
        Repeater {
            model: [["select", "Select (Space plays it)"],
                    ["both", "Set Start and End from Selection"],
                    ["start", "Set Start from Selection"],
                    ["end", "Set End from Selection"],
                    ["delete", "Delete Marker"]]
            SButton {
                required property var modelData
                objectName: "markerMenu_" + modelData[0]
                width: rows.width
                implicitHeight: 22
                alignLeft: true
                bold: false
                fontPx: Theme.textSmall
                text: modelData[1]
                onClicked: menu.pick(modelData[0])
            }
        }
    }
}
