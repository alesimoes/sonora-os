// SPDX-License-Identifier: GPL-3.0-or-later
//
// A track's record-arm button, in the Edit window's track header and on the
// Mix window's strip, drawn as SoloButton draws solo safe. Record Safe
// (TrackMix::record_safe, ADR-0245) recesses it and puts a padlock in its
// corner, as Pro Tools greys a record-safe button: the engine will not arm
// the track, and the button says so before Arm All passes it by. Ctrl-click
// toggles it (ShellModel::armClick). Lit only from the replica, never by the
// press.
import QtQuick
import Sonora

SButton {
    id: b
    property bool armed: false
    property bool safe: false
    // Where the padlock can be found by the tests ("" for none).
    property string padlockName: ""

    text: "R"
    active: armed
    activeColour: Theme.record
    recessed: safe
    // The R steps left so the padlock sits beside it, not over it.
    labelOffset: safe ? -Math.round(width * 0.17) : 0

    Item {
        objectName: b.padlockName
        visible: b.safe
        anchors { right: parent.right; verticalCenter: parent.verticalCenter
                  rightMargin: Math.round(b.width * 0.12); verticalCenterOffset: 1 }
        width: 5; height: 7
        readonly property color ink: b.armed ? Theme.textOnAccent : Theme.textSecondary
        Rectangle {
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top }
            width: 3; height: 5; radius: 1.5
            color: "transparent"
            border { width: 1; color: parent.ink }
        }
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 4; radius: 1
            color: parent.ink
        }
    }
}
