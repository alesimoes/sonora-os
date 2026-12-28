// SPDX-License-Identifier: GPL-3.0-or-later
//
// A knob of AS Drum Trigger's panel with its name and its value under it;
// (cx, cy) is the knob's centre. The value is typed by a double-click on the
// knob, as on every faceplate.
import QtQuick
import Sonora

Item {
    id: labelled
    required property FaceBridge face
    property string param
    property string label
    property real cx
    property real cy

    x: cx - 30
    y: cy - 20
    width: 60
    height: 68
    FaceKnob {
        face: labelled.face; param: labelled.param
        x: 10; look: "knurled"; size: 40
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 45; text: labelled.label; color: "#d9dcde"
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.4 }
    }
    Text {
        objectName: "drumValue_" + labelled.param
        anchors.horizontalCenter: parent.horizontalCenter
        y: 57
        text: labelled.face.shownText(labelled.param)
        color: "#aeb4b7"
        font { family: Theme.fontFamily; pixelSize: 9; features: { "tnum": 1 } }
    }
}
