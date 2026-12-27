// SPDX-License-Identifier: GPL-3.0-or-later
//
// The marked point and the lines of a clip in the hand, over the rulers and
// the tracks (ADR-0387). It takes no mouse.
import QtQuick
import Sonora

Item {
    id: guides
    required property var session
    property real rulersHeight: 0
    readonly property var at: session.guides
    clip: true

    Rectangle {
        objectName: "markLine"
        visible: guides.at.markOn === true
        x: Math.round(guides.at.markX) - 1
        width: 2; height: parent.height
        color: Theme.accent
        // The flag, at the foot of the rulers.
        Rectangle {
            objectName: "markFlag"
            x: -3; y: guides.rulersHeight - height
            width: 8; height: 8
            rotation: 45
            color: Theme.accent
        }
    }
    // Where the clip was grabbed.
    Rectangle {
        objectName: "dragHeldLine"
        visible: guides.at.heldOn === true
        x: Math.round(guides.at.heldX)
        width: 1; height: parent.height
        color: guides.at.caughtHeld === true ? Theme.accent : Theme.textTertiary
    }
    // Its start, with the time it says.
    Rectangle {
        objectName: "dragStartLine"
        visible: guides.at.startOn === true
        x: Math.round(guides.at.startX)
        width: guides.at.caughtStart === true ? 2 : 1; height: parent.height
        color: guides.at.caughtStart === true ? Theme.accent : Theme.text
        Rectangle {
            readonly property bool flips: parent.x + 6 + width > guides.width
            x: flips ? -width - 4 : 4
            y: 2
            width: readout.implicitWidth + 2 * Theme.space2; height: 18
            radius: Theme.radiusSmall
            color: Theme.raised
            border { width: 1; color: guides.at.caughtStart || guides.at.caughtHeld ? Theme.accent : Theme.borderSubtle }
            Text {
                id: readout
                objectName: "dragStartText"
                anchors.centerIn: parent
                text: guides.at.startText + (guides.at.caughtStart || guides.at.caughtHeld ? "  at the mark" : "")
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
            }
        }
    }
}
