// SPDX-License-Identifier: GPL-3.0-or-later
//
// A choice parameter of a faceplate as lit segments side by side. A click
// picks, Alt-click is the default, as on every control.
import QtQuick
import Sonora

Row {
    id: seg
    required property FaceBridge face
    property string param
    property var labels: []
    property int segmentWidth: 44
    property color ink: "#d9dcde"

    objectName: "faceSegments_" + param
    visible: face.has(param)
    spacing: 1

    Repeater {
        model: seg.labels
        Rectangle {
            id: cell
            required property int index
            required property string modelData
            readonly property bool lit: seg.face.now(seg.param).step === index
            objectName: "faceSegment_" + seg.param + "_" + index
            width: seg.segmentWidth
            height: 22
            radius: 2
            color: lit ? "#d9dcde" : "#202224"
            border.color: "#0b0c0d"
            Accessible.role: Accessible.RadioButton
            Accessible.name: seg.face.spec(seg.param).name + " " + modelData
            Accessible.checked: lit
            Text {
                anchors.centerIn: parent
                text: cell.modelData
                color: cell.lit ? "#17191a" : seg.ink
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 0.6 }
            }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: (m) => {
                    if (m.modifiers & Qt.AltModifier) seg.face.reset(seg.param)
                    else seg.face.pick(seg.param, cell.index)
                }
            }
            Tip {
                scale: 1 / seg.face.drawScale
                transformOrigin: Item.Top
                text: seg.face.help(seg.param)
                shown: area.containsMouse
                delay: 500
            }
        }
    }
}
