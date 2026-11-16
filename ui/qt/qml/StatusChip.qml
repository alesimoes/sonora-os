// SPDX-License-Identifier: GPL-3.0-or-later
//
// A condition that holds while it is true (engine offline, no inputs, no
// GPU): a small chip in the toolbar, coloured by severity, with the whole
// message under it on hover or click. It replaces the full-width banner;
// it never goes away while the condition stands, so it does not lie.
import QtQuick
import Sonora

Rectangle {
    id: chip
    property string label
    property string fullText
    property int severity: 2          // 1 caution, 2 alarm
    property string textName: ""
    property bool pinned: false

    readonly property color tone: severity === 2 ? Theme.alarm : Theme.caution

    implicitWidth: Math.min(260, dot.width + chipLabel.implicitWidth + 3 * Theme.space2)
    width: implicitWidth
    height: 22
    radius: 11
    color: severity === 2 ? Theme.alarmSurface : Theme.raised
    border.color: tone

    Rectangle {
        id: dot
        anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
        width: 8; height: 8; radius: 4
        color: chip.tone
    }
    Text {
        id: chipLabel
        anchors {
            left: dot.right; leftMargin: Theme.space2
            right: parent.right; rightMargin: Theme.space2
            verticalCenter: parent.verticalCenter
        }
        text: chip.label
        elide: Text.ElideRight
        color: chip.tone
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
    }
    MouseArea {
        id: hover
        anchors.fill: parent
        hoverEnabled: true
        onClicked: chip.pinned = !chip.pinned
    }

    // The whole message: the engine's reason says what to do.
    Rectangle {
        objectName: "chipDetail"
        visible: chip.pinned || hover.containsMouse
        anchors { right: parent.right; top: parent.bottom; topMargin: Theme.space1 }
        width: 380
        height: detail.implicitHeight + 2 * Theme.space3
        radius: Theme.radius
        color: Theme.raised
        border.color: chip.tone
        z: 30
        Text {
            id: detail
            objectName: chip.textName
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
            text: chip.fullText
            wrapMode: Text.WordWrap
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
