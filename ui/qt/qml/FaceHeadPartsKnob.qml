// SPDX-License-Identifier: GPL-3.0-or-later
//
// A knob of a head with its legend. The item is a point: its `x` and `y` are the
// knob's centre. The legend is under the knob, or over it (`labelAbove`, with
// the value under the knob, as on the shelf).
import QtQuick
import Sonora

Item {
    id: part
    required property FaceBridge face
    property string param
    property string label
    property color ink: "#101113"
    property color capColour: "#161514"
    property string look: "cap"
    property int size: 40
    property bool labelAbove: false
    property bool showValue: false
    property int labelPx: 10
    // The most the words may take, so neighbours never meet.
    property real room: size + 26

    visible: face.has(param)

    FaceKnob {
        face: part.face
        param: part.param
        x: -size / 2; y: -size / 2
        size: part.size
        look: part.look
        capColour: part.capColour
        ticks: false
    }
    Text {
        objectName: "faceLabel_" + part.param
        x: -part.room / 2; width: part.room
        y: part.labelAbove ? -part.size / 2 - part.labelPx - 8 : part.size / 2 + 6
        horizontalAlignment: Text.AlignHCenter
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7
        text: part.label
        color: part.ink
        font { family: Theme.fontFamily; pixelSize: part.labelPx; weight: Font.Bold }
    }
    Text {
        objectName: "faceValue_" + part.param
        visible: part.showValue
        x: -part.room / 2; width: part.room
        y: part.size / 2 + 4
        horizontalAlignment: Text.AlignHCenter
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7
        text: part.face.shownText(part.param)
        color: part.ink
        font { family: Theme.fontFamily; pixelSize: 10; features: { "tnum": 1 } }
    }
}
