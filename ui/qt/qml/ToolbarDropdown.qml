// SPDX-License-Identifier: GPL-3.0-or-later
//
// A value-plus-chevron field (Grid, Nudge). A click opens the list of every
// value; picking one sets it, and the list closes when the pointer leaves
// both the field and the list (this window has no click-away catcher).
import QtQuick
import QtQuick.Effects
import Sonora

Item {
    id: dd
    property string caption
    property string value
    property var values: []
    property bool open: false
    // Forced by a test; the real source is the mouse.
    property bool hot: fieldArea.containsMouse
    signal picked(string value)

    implicitWidth: 62
    implicitHeight: 28
    width: implicitWidth
    height: implicitHeight
    Accessible.role: Accessible.ComboBox
    Accessible.name: caption

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: dd.open || dd.hot ? Theme.hover : Theme.sunken
        border.color: dd.open ? Theme.accent : Theme.borderSubtle
        Column {
            anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter }
            Text {
                text: dd.caption
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
            }
            Text {
                objectName: "dropdownValue"
                text: dd.value
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            }
        }
        Image {
            id: chev
            visible: false
            anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
            width: 16; height: 16
            sourceSize: Qt.size(16 * Screen.devicePixelRatio, 16 * Screen.devicePixelRatio)
            source: "../icons/chevron-down.svg"
        }
        MultiEffect {
            anchors.fill: chev; source: chev
            colorization: 1.0; colorizationColor: Theme.textSecondary
        }
    }
    MouseArea {
        id: fieldArea
        objectName: "dropdownField"
        anchors.fill: parent
        hoverEnabled: true
        onClicked: dd.open = !dd.open
    }
    Rectangle {
        id: list
        objectName: "dropdownList"
        visible: dd.open
        z: 60
        y: dd.height + 2
        width: Math.max(dd.width, 76)
        height: col.height + 2
        radius: Theme.radius
        color: Theme.raised
        border.color: Theme.borderStrong
        HoverHandler { id: listHover }
        Column {
            id: col
            x: 1; y: 1
            width: parent.width - 2
            Repeater {
                model: dd.values
                Rectangle {
                    id: row
                    required property string modelData
                    objectName: "dropdownRow"
                    width: col.width; height: 24
                    color: rowArea.containsMouse ? Theme.hover : "transparent"
                    Text {
                        anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
                        text: row.modelData
                        color: row.modelData === dd.value ? Theme.accent : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                    }
                    MouseArea {
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { dd.open = false; dd.picked(row.modelData) }
                    }
                }
            }
        }
    }
    Timer {
        id: closer
        interval: 1
        onTriggered: if (!fieldArea.containsMouse && !listHover.hovered) dd.open = false
    }
    Connections {
        target: fieldArea
        function onContainsMouseChanged() { if (dd.open && !fieldArea.containsMouse) closer.restart() }
    }
    Connections {
        target: listHover
        function onHoveredChanged() { if (dd.open && !listHover.hovered) closer.restart() }
    }
}
