// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "brass" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more.
// Standby, the four input jacks and the lamp are drawn only: not parameters,
// no hover, no tab stop. The mains switch is bypass.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "gain", "gain_2", "cascade", "bass", "middle", "treble", "presence"
    ]

    readonly property color ink: "#17120a"
    readonly property color gold: "#b9964a"
    readonly property color cream: "#ece9e2"
    readonly property real knobY: 221

    objectName: "faceHeadBrass"
    width: 900
    height: 314

    // Black covering, a handle, corner caps.
    Rectangle {
        x: 360; y: 4; width: 180; height: 22; radius: 9
        color: "transparent"
        border { color: "#0b0b0b"; width: 8 }
    }
    FacePanel {
        x: 14; y: 18; width: 872; height: 290
        radius: 12
        ears: false
        finish: "grain"
        paintTop: "#242322"
        paintBottom: "#171615"
        border.color: "#000000"
    }
    Repeater {
        model: [[16, 20], [856, 20], [16, 278], [856, 278]]
        Rectangle {
            required property var modelData
            x: modelData[0]; y: modelData[1]
            width: 28; height: 28; radius: 8
            color: "#0b0b0b"
            border.color: "#6b6e73"
        }
    }
    // Piping and the seam between the two halves of the front.
    Rectangle {
        x: 30; y: 34; width: 840; height: 250; radius: 4
        color: "transparent"
        border { color: head.gold; width: 2 }
    }
    Rectangle { x: 30; y: 134; width: 840; height: 2; color: head.gold }

    // Our own name plate.
    Rectangle {
        x: 330; y: 58; width: 240; height: 56; radius: 4
        color: "#101010"
        border { color: head.gold; width: 1.5 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 6
            text: "AS Brass"
            color: head.cream
            font { family: Theme.fontFamily; pixelSize: 24; weight: Font.Bold; letterSpacing: 2 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 37
            text: "CASCADE 100"
            color: "#a9a69e"
            font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 3 }
        }
    }

    // The brushed gold panel.
    FacePanel {
        x: 40; y: 170; width: 820; height: 100
        ears: false
        finish: "brushed"
        paintTop: "#d0b069"
        paintBottom: "#bd9d54"
        ink: head.ink
    }

    // Inline components cannot see this file's ids: their values are literal
    // and each dial is handed the bridge where it is used.
    component Legend: Text {
        property real centre: 0
        property real middle: 0
        property int px: 10
        x: centre - width / 2
        y: middle - height / 2
        color: "#17120a"
        font { family: Theme.fontFamily; pixelSize: px; weight: Font.Bold }
    }
    // Ticks all round, figures at the ends and noon only: the knobs stand 70 apart.
    component Dial: FaceKnob {
        property real centre: 0
        x: centre - size / 2
        y: 221 - size / 2
        size: 40
        look: "cap"
        capColour: "#cdb066"
        marks: ["0", "", "", "", "", "5", "", "", "", "", "10"]
        markRadius: 30
        markPx: 7
        ink: "#17120a"
    }

    FaceToggle {
        x: 68 - width / 2; y: head.knobY - height / 2
        face: head.face
        up: !head.bypassed
        onFlipped: head.bypassClicked()
        hint: "Power (bypass)"
        upLabel: "ON"
        downLabel: "OFF"
        ink: head.ink
        labelPx: 8
    }
    // Standby: drawn only.
    Item {
        x: 112; y: head.knobY
        Rectangle {
            x: -9; y: -9; width: 18; height: 18; radius: 9
            color: "#b9bcc0"
            border.color: "#55585c"
        }
        Rectangle { x: -3; y: -16; width: 6; height: 18; radius: 3; color: "#d8dadd"; border.color: "#6b6e72" }
    }
    Legend { centre: 112; middle: 190; px: 8; text: "STANDBY" }
    Legend { centre: 112; middle: 257; px: 8; text: "ON" }
    // Lamp.
    Rectangle {
        x: 143; y: head.knobY - 11; width: 22; height: 22; radius: 11
        color: "#9b9da1"
        Rectangle {
            anchors.centerIn: parent
            width: 16; height: 16; radius: 8
            color: head.bypassed ? "#4a1d1a" : "#e0342a"
        }
    }

    Dial { face: head.face; centre: 214; param: "presence" }
    Legend { centre: 214; middle: 261; text: "PRESENCE" }
    Dial { face: head.face; centre: 284; param: "bass" }
    Legend { centre: 284; middle: 261; text: "BASS" }
    Dial { face: head.face; centre: 354; param: "middle" }
    Legend { centre: 354; middle: 261; text: "MIDDLE" }
    Dial { face: head.face; centre: 424; param: "treble" }
    Legend { centre: 424; middle: 261; text: "TREBLE" }

    Legend { centre: 532; middle: 177; text: "VOLUME" }
    Rectangle { x: 464; y: 182; width: 36; height: 1; color: "#7d672f" }
    Rectangle { x: 564; y: 182; width: 36; height: 1; color: "#7d672f" }
    Dial { face: head.face; centre: 497; param: "gain" }
    Legend { centre: 497; middle: 261; text: "I  BRIGHT" }
    Dial { face: head.face; centre: 567; param: "gain_2" }
    Legend { centre: 567; middle: 261; text: "II  NORMAL" }

    // Mini, and a little low: a word at each end leaves its title the top edge.
    Legend { centre: 640; middle: 177; px: 9; text: "CASCADE" }
    FaceToggle {
        x: 640 - width / 2; y: 184
        mini: true
        face: head.face
        param: "cascade"
        upLabel: "IN"
        downLabel: "OUT"
        ink: head.ink
        labelPx: 8
    }

    Legend { centre: 739; middle: 184; text: "INPUTS" }
    Repeater {
        model: [[714, 207], [764, 207], [714, 245], [764, 245]]
        Rectangle {
            required property var modelData
            x: modelData[0] - 10; y: modelData[1] - 10
            width: 20; height: 20; radius: 10
            color: "#d6d4cf"
            border.color: "#4b4b4b"
            Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 4.5; color: "#0a0a0a" }
        }
    }
    Legend { centre: 692; middle: 207; px: 9; text: "1" }
    Legend { centre: 692; middle: 245; px: 9; text: "1" }
    Legend { centre: 786; middle: 207; px: 9; text: "2" }
    Legend { centre: 786; middle: 245; px: 9; text: "2" }
}
