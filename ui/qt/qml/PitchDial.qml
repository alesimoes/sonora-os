// SPDX-License-Identifier: GPL-3.0-or-later
//
// One dial of the Pitch editor's inspector: label, knob, value. Each is written
// out where it is used, never built from a list model: a rebuilt delegate drops
// the knob under the hand.
import QtQuick
import Sonora

Column {
    id: dial
    property string label
    property string value
    property real position: 0
    property real origin: 0   // the default, where double-click returns it
    property bool live: true
    signal turned(real position)
    signal began()  // a drag of the knob starts: one undo step
    signal ended()

    width: 70
    spacing: 1
    opacity: live ? 1.0 : 0.4

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        text: dial.label
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold; letterSpacing: 1 }
    }
    Knob {
        anchors.horizontalCenter: parent.horizontalCenter
        diameter: 38
        enabled: dial.live
        accessibleName: dial.label
        accessibleValue: dial.value
        valueText: dial.value
        position: dial.position
        origin: dial.origin
        defaultPosition: dial.origin
        onBegin: dial.began()
        onEnd: dial.ended()
        onMoved: (p) => dial.turned(p)
        onReset: dial.turned(dial.origin)
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        text: dial.value
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
    }
}
