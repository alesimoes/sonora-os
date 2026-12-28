// SPDX-License-Identifier: GPL-3.0-or-later
//
// A dark push button of AS Drum Trigger's panel. Unusable, it says why in
// its tooltip and does nothing.
import QtQuick
import Sonora

Rectangle {
    id: button
    required property FaceBridge face
    property string label
    property string hint
    property bool usable: true
    property bool lit: false
    signal clicked()

    height: 22
    radius: 3
    color: lit ? "#d9dcde" : area.pressed && usable ? "#4a4f53" : "#1d1f21"
    border.color: "#0b0c0d"
    opacity: usable ? 1 : 0.45
    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.description: hint

    Text {
        anchors.centerIn: parent
        text: button.label
        color: button.lit ? "#17191a" : "#d9dcde"
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: if (button.usable) button.clicked()
    }
    Tip {
        scale: 1 / button.face.drawScale
        transformOrigin: Item.Top
        text: button.hint
        shown: area.containsMouse
        delay: 500
    }
}
