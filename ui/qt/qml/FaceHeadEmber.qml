// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "ember" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more.
//
// A compact head with a light shell: a carrying handle, a framed name over an
// amber legend strip, one row of pointer knobs. Original drawing.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "gain", "bass", "middle", "treble", "master", "power"
    ]

    readonly property color ink: "#141312"
    readonly property color shell: "#e7e2d4"
    readonly property real row: 244

    objectName: "faceHeadEmber"
    width: 900
    height: 314

    component Legend: Text {
        property real cx: 0
        x: cx - width / 2
        color: "#141312"
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }

    // Handle, shell and feet.
    Rectangle { x: 346; y: 62; width: 208; height: 28; radius: 9; color: "transparent"
                border { color: "#0b0b0b"; width: 9 } }
    Repeater {
        model: [346, 524]
        Rectangle { required property int modelData; x: modelData; y: 74; width: 30; height: 10; color: "#a98d4c" }
    }
    Repeater {
        model: [232, 638]
        Rectangle { required property int modelData; x: modelData; y: 298; width: 30; height: 8; radius: 3
                    color: "#0b0b0b" }
    }
    Rectangle { x: 180; y: 80; width: 540; height: 218; radius: 12; color: head.shell
                border { color: "#000000"; width: 2 } }
    Repeater {
        model: [Qt.point(182, 82), Qt.point(690, 82), Qt.point(182, 268), Qt.point(690, 268)]
        Rectangle { required property point modelData; x: modelData.x; y: modelData.y; width: 28; height: 28
                    radius: 8; color: "#0b0b0b"; border.color: "#6b6e73" }
    }

    // Name plate.
    Rectangle { x: 214; y: 96; width: 472; height: 66; color: "#f1ede1"; border { color: head.ink; width: 2 } }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 102
        text: "AS Ember"
        color: head.ink
        font { family: Theme.fontFamily; pixelSize: 30; weight: Font.Bold; letterSpacing: 2 }
    }
    Legend { cx: 450; y: 142; text: "COMPACT 15"; color: "#55524b"; font.letterSpacing: 3 }

    // The legend strip.
    Rectangle { x: 192; y: 169; width: 516; height: 28; color: "#e8892b"; border { color: head.ink; width: 3 } }
    Repeater {
        model: [["POWER", 227], ["OUTPUT", 281], ["VOLUME", 372], ["BASS", 434], ["MIDDLE", 492],
                ["TREBLE", 550], ["GAIN", 612], ["GUITAR", 674]]
        Legend { required property var modelData; cx: modelData[1]; y: 177; text: modelData[0] }
    }

    // Controls.
    FaceToggle {
        face: head.face
        mini: true
        x: 227 - width / 2
        y: head.row - height / 2
        up: !head.bypassed
        upLabel: "ON"; downLabel: "OFF"
        ink: head.ink; labelPx: 9
        hint: "Power: off bypasses the amplifier"
        onFlipped: head.bypassClicked()
    }
    FaceToggle {
        face: head.face
        param: "power"
        mini: true
        x: 281 - width / 2
        y: head.row - height / 2
        upLabel: "7 W"; downLabel: "15 W"
        ink: head.ink; labelPx: 9
    }
    // The lamp: lit while the amplifier is in.
    Rectangle { x: 316; y: head.row - 12; width: 24; height: 24; radius: 12; color: "#9b9da1" }
    Rectangle { x: 319; y: head.row - 9; width: 18; height: 18; radius: 9
                color: head.bypassed ? "#5a4320" : "#ffb33c" }

    FaceKnob { face: head.face; param: "master"; look: "pointer"; size: 42; x: 372 - size / 2; y: head.row - size / 2 }
    FaceKnob { face: head.face; param: "bass"; look: "pointer"; size: 34; x: 434 - size / 2; y: head.row - size / 2 }
    FaceKnob { face: head.face; param: "middle"; look: "pointer"; size: 34; x: 492 - size / 2; y: head.row - size / 2 }
    FaceKnob { face: head.face; param: "treble"; look: "pointer"; size: 34; x: 550 - size / 2; y: head.row - size / 2 }
    FaceKnob { face: head.face; param: "gain"; look: "pointer"; size: 42; x: 612 - size / 2; y: head.row - size / 2 }

    // The input socket: decorative.
    Rectangle { x: 664; y: head.row - 10; width: 20; height: 20; radius: 10; color: "#d6d4cf"
                border.color: "#4b4b4b" }
    Rectangle { x: 669.5; y: head.row - 4.5; width: 9; height: 9; radius: 4.5; color: "#0a0a0a" }
}
