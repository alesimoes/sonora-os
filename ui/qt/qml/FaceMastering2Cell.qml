// SPDX-License-Identifier: GPL-3.0-or-later
//
// One control of a stage's panel on the AS Mastering faceplate: its word, the
// control the parameter calls for (a switch, a choice or a knob) and, under a
// knob, the value with its unit.
import QtQuick
import Sonora

Item {
    id: cell
    required property FaceBridge face
    property string param
    property string label
    // Read in this unit where the format can only say "dB" ("LUFS", "dBTP").
    property string unit: ""
    property color ink: "#efe6c8"
    property int knobSize: 30
    readonly property string control: face.spec(param).control !== undefined ? face.spec(param).control : "knob"
    readonly property string valueText: {
        const t = face.now(param).text
        return unit !== "" ? t.replace(/ dB$/, " " + unit) : t
    }

    objectName: "m2Cell_" + param
    width: 75; height: 64
    visible: face.has(param)
    // Over its neighbours while a value is typed or a tip shows.
    z: hovering.hovered ? 20 : 0
    HoverHandler { id: hovering }

    Text {
        width: parent.width; height: 13
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: cell.label
        color: cell.ink; opacity: 0.85
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }
    Loader {
        anchors.horizontalCenter: parent.horizontalCenter
        y: cell.control === "knob" ? 15 : 20
        sourceComponent: cell.control === "toggle" ? toggle : cell.control === "choices" || cell.face.spec(cell.param).labels.length > 0 ? choice : knob
    }
    Component { id: toggle; FaceMastering2Button { face: cell.face; param: cell.param; textOn: "ON"; textOff: "OFF" } }
    Component { id: choice; FaceMastering2Choice { face: cell.face; param: cell.param } }
    Component { id: knob; FaceKnob { face: cell.face; param: cell.param; size: cell.knobSize; look: "mini"; ink: cell.ink } }
    Text {
        objectName: "m2Value_" + cell.param
        visible: cell.control === "knob" && cell.face.spec(cell.param).labels.length === 0
        y: 17 + cell.knobSize
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: cell.valueText
        color: cell.ink
        font { family: Theme.fontFamily; pixelSize: 10; features: { "tnum": 1 } }
    }
}
