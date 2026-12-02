// SPDX-License-Identifier: GPL-3.0-or-later
//
// One row of a drop-down menu: label on the left, the active profile's key
// right-aligned, an arrow when it opens a submenu. A row with nothing to act
// on is dimmed, never hidden, and still answers a click: the command then
// says on the status line why it did nothing.
import QtQuick
import Sonora

Item {
    id: row
    property string text
    property string shortcut
    property bool available: true
    property bool current: false
    property bool submenu: false
    readonly property bool hovered: area.containsMouse
    signal clicked()
    signal entered()

    implicitHeight: 24

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusSmall
        color: row.current ? Theme.highlight : "transparent"
    }
    Text {
        id: label
        anchors {
            left: parent.left; leftMargin: Theme.space2
            right: keyText.left; rightMargin: Theme.space2
            verticalCenter: parent.verticalCenter
        }
        text: row.text
        elide: Text.ElideRight
        color: row.available ? Theme.text : Theme.textTertiary
        font.pixelSize: Theme.textBody
        font.family: Theme.fontFamily
    }
    Text {
        id: keyText
        anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
        text: row.submenu ? "▸" : row.shortcut
        color: row.available ? Theme.textSecondary : Theme.textTertiary
        font.pixelSize: Theme.textSmall
        font.family: Theme.fontFamily
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onEntered: row.entered()
        onClicked: row.clicked()
    }
}
