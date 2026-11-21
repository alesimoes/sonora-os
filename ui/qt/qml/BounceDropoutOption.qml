// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Stop and discard on dropout" (ADR-0306): off by default, a real-time
// bounce keeps its file and flags the gaps; on, the engine abandons the file
// at the first dropout. Shown only where it can mean something: Real time, on
// an engine that reads the word.
import QtQuick
import Sonora

Row {
    id: option
    required property var owner
    visible: owner.realTime && owner.shell.bounceDropoutsAvailable
    spacing: Theme.space2
    height: 16

    Rectangle {
        objectName: "bounceStopOnDropout"
        width: 16; height: 16
        radius: Theme.radiusSmall
        color: option.owner.shell.bounceStopOnDropout ? Theme.accent : Theme.window
        border.color: Theme.borderStrong
        property bool checked: option.owner.shell.bounceStopOnDropout
        Text {
            anchors.centerIn: parent
            visible: parent.checked
            text: "✓"
            color: Theme.textOnAccent
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
        MouseArea {
            anchors.fill: parent
            onClicked: option.owner.shell.bounceStopOnDropout = !option.owner.shell.bounceStopOnDropout
        }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "Stop and discard on dropout"
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
