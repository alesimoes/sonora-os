// SPDX-License-Identifier: GPL-3.0-or-later
//
// A rotary selector of a hardware-style faceplate: a round hub with a
// tapered paddle handle that points at one of a few positions printed on an
// arc above it. Bound to a stepped parameter. A click on a printed position
// picks it; a click on the handle's left or right half steps down or up; the
// wheel steps; Alt-click is the default.
import QtQuick
import Sonora

Item {
    id: sel
    required property FaceBridge face
    property string param
    // What is printed at each step, in order.
    property var marks: []
    property color ink: "#efe6c8"
    property int markPx: 12
    property int size: 46
    // The arc the positions are printed on, in degrees either side of up.
    property real spread: 62
    // Many positions: each printed along the radius, so they do not run into each other.
    property bool radial: false
    readonly property int count: marks.length
    readonly property int step: Math.max(0, face.now(param).step)
    function degOf(i) { return count < 2 ? 0 : -spread + 2 * spread * i / (count - 1) }

    objectName: "faceSelector_" + param
    width: size
    height: size
    visible: face.has(param)

    Accessible.role: Accessible.ComboBox
    Accessible.name: face.spec(param).name
    Accessible.description: face.now(param).text

    function go(by) {
        const next = Math.max(0, Math.min(count - 1, step + by))
        if (next !== step) face.pick(param, next)
    }

    Rectangle {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 2
        width: sel.size + 4; height: width; radius: width / 2
        color: "#40000000"
    }
    Rectangle {
        anchors.centerIn: parent
        width: sel.size * 0.74; height: width; radius: width / 2
        border.color: "#000000"
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#333335" }
            GradientStop { position: 1.0; color: "#0b0b0b" }
        }
    }
    // The paddle: wide at the hub, narrower at the tip, a cream line on it.
    Item {
        objectName: "faceSelectorHandle_" + sel.param
        anchors.fill: parent
        rotation: sel.degOf(sel.step)
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: -sel.size * 0.12
            width: sel.size * 0.3; height: sel.size * 0.72
            radius: width * 0.3
            border.color: "#000000"
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: "#0e0e0e" }
                GradientStop { position: 0.5; color: "#39393b" }
                GradientStop { position: 1.0; color: "#0e0e0e" }
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 2
                width: 1.5; height: parent.height * 0.45
                color: "#f4f1e6"
            }
        }
    }

    MouseArea {
        id: handArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => {
            if (m.modifiers & Qt.AltModifier) sel.face.reset(sel.param)
            else sel.go(m.x < width / 2 ? -1 : 1)
        }
        onWheel: (w) => { if (sel.face.wheelEnabled) sel.go(w.angleDelta.y > 0 ? 1 : -1) }
    }

    // The printed positions; each is a target of its own.
    Repeater {
        model: sel.marks
        Item {
            id: mark
            required property int index
            required property var modelData
            readonly property real rad: sel.degOf(index) * Math.PI / 180
            // Along the radius the word starts outside the hub and the handle, however long it is.
            readonly property real ring: sel.radial ? sel.size * 0.5 + 8 + markText.implicitWidth / 2 : sel.size * 0.5 + 13
            x: sel.width / 2 + ring * Math.sin(rad)
            y: sel.height / 2 - ring * Math.cos(rad)
            Text {
                id: markText
                anchors.centerIn: parent
                // Along the radius, turned so it is never upside down.
                rotation: !sel.radial ? 0 : sel.degOf(mark.index) > 0 ? sel.degOf(mark.index) - 90 : sel.degOf(mark.index) + 90
                text: mark.modelData
                color: sel.ink
                opacity: sel.step === mark.index ? 1 : 0.75
                font { family: Theme.fontFamily; pixelSize: sel.markPx
                       weight: sel.step === mark.index ? Font.Bold : Font.DemiBold }
            }
            MouseArea {
                objectName: "faceSelectorMark_" + sel.param + "_" + mark.index
                anchors.centerIn: parent
                width: sel.radial ? 12 : Math.max(16, markText.implicitWidth + 4); height: sel.radial ? 12 : 16
                cursorShape: Qt.PointingHandCursor
                onClicked: sel.face.pick(sel.param, mark.index)
            }
        }
    }
    Tip {
        scale: 1 / sel.face.drawScale
        transformOrigin: Item.Top
        text: sel.face.spec(sel.param).name + ": " + sel.face.now(sel.param).text + (sel.face.help(sel.param) !== "" ? "\n" + sel.face.help(sel.param) : "")
        shown: handArea.containsMouse
        delay: 500
    }
}
