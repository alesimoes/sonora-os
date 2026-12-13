// SPDX-License-Identifier: GPL-3.0-or-later
//
// A channel strip's fader cap: a raised rectangle with a line across it at
// the value. It is outlined in the mode's colour while the volume lane plays
// on it as an offset (ADR-0373). It reads
// the strip (`strip`) and owns none of its state; the strip places it.
import QtQuick
import Sonora

Rectangle {
    id: cap
    required property Item strip
    readonly property bool marked: strip.laneFader
    readonly property color mark: strip.laneColour
    objectName: "faderCap"
    width: Math.min(28, strip.width * 0.36)
    radius: Theme.radius
    color: Theme.hover
    border.color: marked ? mark : Theme.borderStrong
    border.width: marked ? 2 : 1
    Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top; margins: 2 } height: 1; color: Theme.highlight }
    Rectangle { anchors.centerIn: parent; width: parent.width - 6; height: 2
                color: cap.marked ? cap.mark : Theme.text }
}
