// SPDX-License-Identifier: GPL-3.0-or-later
//
// A pilot or channel lamp, lit or dark.
import QtQuick
import Sonora

Rectangle {
    id: lamp
    property bool lit: true
    property color colour: "#e0342a"
    width: 14
    height: 14
    radius: width / 2
    color: "#c8cbce"
    border.color: "#6b6e72"
    Rectangle {
        anchors.centerIn: parent
        width: lamp.width * 0.65; height: width; radius: width / 2
        color: lamp.lit ? lamp.colour : Qt.darker(lamp.colour, 3)
    }
}
