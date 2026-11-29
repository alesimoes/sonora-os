// SPDX-License-Identifier: GPL-3.0-or-later
//
// The meter selector of a hardware-style faceplate: a pointer knob with a
// few printed positions round its top (GAIN REDUCTION, OUTPUT +10, OUTPUT
// +4). It chooses what the needle reads; it is a view of the meter, not a
// parameter of the plug-in, and is not kept with the session. A click on
// the knob goes to the next position, a click on a printed position to it.
import QtQuick
import Sonora

Item {
    id: sel
    required property FaceBridge face
    property var labels: []
    property int current: 0
    property color ink: "#2a2c2e"
    property int size: 52
    // The arc the positions are printed on, in degrees either side of up.
    property real spread: 55
    signal picked(int index)
    function degOf(i) { return labels.length < 2 ? 0 : -spread + 2 * spread * i / (labels.length - 1) }

    objectName: "faceMeterSelect"
    width: size
    height: size

    Rectangle {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 2
        width: sel.size + 4; height: width; radius: width / 2
        color: "#40000000"
    }
    Rectangle {
        objectName: "faceMeterSelectKnob"
        anchors.centerIn: parent
        width: sel.size; height: sel.size; radius: sel.size / 2
        border.color: "#000000"
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#3a3a3c" }
            GradientStop { position: 1.0; color: "#0a0a0a" }
        }
        rotation: sel.degOf(sel.current)
        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: -3; width: 8; height: 11; radius: 1; color: "#101010" }
        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: -1; width: 2.5; height: sel.size * 0.46; radius: 1; color: "#f4f1e6" }
    }
    MouseArea {
        id: knobArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: sel.picked((sel.current + 1) % Math.max(1, sel.labels.length))
    }
    Repeater {
        model: sel.labels
        Item {
            id: mark
            required property int index
            required property string modelData
            readonly property real rad: sel.degOf(index) * Math.PI / 180
            readonly property real ring: sel.size * 0.5 + 16
            x: sel.width / 2 + ring * Math.sin(rad) + (index === 0 && sel.labels.length > 2 ? 0 : 0)
            y: sel.height / 2 - ring * Math.cos(rad)
            Text {
                id: markText
                // Left of the knob the words end at the mark, right of it they start there.
                x: mark.rad < -0.1 ? -width : mark.rad > 0.1 ? 0 : -width / 2
                y: -height / 2
                text: mark.modelData
                color: sel.ink
                opacity: sel.current === mark.index ? 1 : 0.7
                font { family: Theme.fontFamily; pixelSize: 7; letterSpacing: 1
                       weight: sel.current === mark.index ? Font.Bold : Font.Normal }
            }
            MouseArea {
                objectName: "faceMeterSelect_" + mark.index
                x: markText.x - 2; y: -8
                width: markText.width + 4; height: 16
                cursorShape: Qt.PointingHandCursor
                onClicked: sel.picked(mark.index)
            }
        }
    }
    Tip {
        scale: 1 / sel.face.drawScale
        transformOrigin: Item.Top
        text: "What the meter reads. Click for the next"
        shown: knobArea.containsMouse
        delay: 500
    }
}
