// SPDX-License-Identifier: GPL-3.0-or-later
//
// The concentric control of a console module: an outer ring that steps a
// frequency selector and an inner capped knob for the gain, on one centre.
// The ring is turned by drag and wheel like any knob (the hand is Knob.qml's)
// and its printed positions are buttons of their own, so a frequency is one
// click away. The inner knob is a FaceKnob stacked over the ring's middle.
import QtQuick
import Sonora

Item {
    id: dual
    required property FaceBridge face
    // The stepped (choice) parameter of the ring, and the gain at the centre.
    property string ringParam
    property string gainParam
    // What is printed round the ring, one per step, least first.
    property var ringMarks: []
    property int size: 80
    property int gainSize: 46
    property color capColour: "#a9b0b3"
    property color ink: "#f1efe6"
    property color accent: "#ffd34d"
    property int markPx: 10
    property real markRadius: size / 2 + 8

    readonly property int count: ringMarks.length
    readonly property int step: face.now(ringParam).step
    function degAt(i) { return -135 + 270 * i / Math.max(1, count - 1) }

    objectName: "faceDual_" + ringParam
    width: size
    height: size
    z: gain.z
    visible: face.has(ringParam)

    Rectangle {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 2
        width: dual.size + 4; height: width; radius: width / 2
        color: "#40000000"
    }
    Rectangle {
        objectName: "faceDualRing_" + dual.ringParam
        anchors.fill: parent
        radius: width / 2
        border.color: "#22262a"
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#d7dadc" }
            GradientStop { position: 1.0; color: "#83888c" }
        }
        // The pointer of the ring, a white bar at its rim.
        Item {
            anchors.fill: parent
            rotation: dual.degAt(Math.max(0, dual.step))
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 2
                width: 4; height: (dual.size - dual.gainSize) / 2 - 3; radius: 1
                color: "#ffffff"
                border.color: "#101010"
            }
        }
    }
    Knob {
        id: ring
        objectName: "faceKnob_" + dual.ringParam
        anchors.centerIn: parent
        plain: true
        diameter: dual.size - 12
        tipScale: 1 / dual.face.drawScale
        wheelEnabled: dual.face.wheelEnabled
        position: dual.face.now(dual.ringParam).position
        defaultPosition: dual.face.spec(dual.ringParam).defaultPosition
        accessibleName: dual.face.spec(dual.ringParam).name
        accessibleValue: dual.face.now(dual.ringParam).text
        valueText: dual.face.now(dual.ringParam).text
        hintText: dual.face.hint(dual.ringParam)
        onBegin: dual.face.begin()
        onMoved: (p) => dual.face.move(dual.ringParam, p)
        onEnd: dual.face.end()
        onReset: dual.face.reset(dual.ringParam)
    }
    FaceKnob {
        id: gain
        anchors.centerIn: parent
        face: dual.face
        param: dual.gainParam
        look: "cap"
        capColour: dual.capColour
        size: dual.gainSize
    }
    // Over the ring's hand, whose square covers the diagonal numbers.
    Repeater {
        model: dual.ringMarks
        Item {
            id: mark
            required property int index
            required property var modelData
            readonly property real rad: dual.degAt(index) * Math.PI / 180
            x: dual.width / 2 + dual.markRadius * Math.sin(rad)
            y: dual.height / 2 - dual.markRadius * Math.cos(rad)
            Text {
                id: label
                objectName: "faceMark_" + dual.ringParam + "_" + mark.index
                x: Math.sin(mark.rad) > 0.2 ? 0 : Math.sin(mark.rad) < -0.2 ? -width : -width / 2
                y: Math.abs(Math.sin(mark.rad)) <= 0.2 ? (Math.cos(mark.rad) > 0 ? -height : 0) : -height / 2
                text: mark.modelData
                color: dual.step === mark.index ? dual.accent : dual.ink
                font { family: Theme.fontFamily; pixelSize: dual.markPx; weight: Font.Bold }
                // At least 24 x 16 under the hand, whatever the word's size.
                MouseArea {
                    objectName: "faceMarkArea_" + dual.ringParam + "_" + mark.index
                    anchors.centerIn: parent
                    width: Math.max(24, parent.width); height: Math.max(16, parent.height)
                    cursorShape: Qt.PointingHandCursor
                    onClicked: dual.face.pick(dual.ringParam, mark.index)
                }
            }
        }
    }
}
