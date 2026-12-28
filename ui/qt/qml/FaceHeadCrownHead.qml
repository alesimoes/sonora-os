// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "crown head" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more.
//
// Black covering with white piping, a gold panel with silver-capped knobs: the
// master stands before the preamp, as on the unit, and the inputs are at the
// right. POWER is the insert's bypass; STANDBY and the jacks are drawn only.
// Everything here is our own drawing.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "gain", "master", "bass", "middle", "treble", "presence"
    ]

    readonly property color ink: "#15110a"
    readonly property color piping: "#e8e1cc"

    objectName: "faceHeadCrownHead"
    width: 900
    height: 314

    component Legend: Text {
        property real cx: 0
        property real cy: 0
        property int px: 8
        x: cx - width / 2
        y: cy - height / 2
        color: head.ink
        font { family: Theme.fontFamily; pixelSize: px; weight: Font.Bold }
    }

    component Dial: FaceKnob {
        property real cx: 0
        property string caption
        face: head.face
        x: cx - size / 2
        y: 221 - size / 2
        size: 40
        look: "cap"
        capColour: "#d3d5d8"
        pointerColour: "#1a1a1a"
        marks: ["0", "", "", "", "", "5", "", "", "", "", "10"]
        markPx: 7
        markRadius: 30
        ink: head.ink
        Legend { cx: parent.width / 2; cy: parent.height / 2 + 39; px: 10; text: parent.caption }
    }

    // A rocker: red half up when on.
    component Rocker: Rectangle {
        property bool lit: true
        width: 20
        height: 32
        radius: 2
        color: "#0c0c0c"
        border.color: "#6c6c6c"
        Rectangle {
            x: 2
            y: parent.lit ? 2 : 16
            width: 16
            height: 14
            color: parent.lit ? "#8e2a22" : "#33302d"
        }
    }

    component Jack: Rectangle {
        property real cx: 0
        x: cx - width / 2
        y: 211
        width: 20
        height: 20
        radius: 10
        color: "#d6d4cf"
        border.color: "#4b4b4b"
        Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 4.5; color: "#0a0a0a" }
    }

    // The carrying handle and its two ends.
    Rectangle {
        x: 360; y: 4; width: 180; height: 26; radius: 9
        color: "transparent"
        border { color: "#0b0b0b"; width: 9 }
    }
    Rectangle { x: 346; y: 14; width: 30; height: 8; color: "#a98d4c" }
    Rectangle { x: 524; y: 14; width: 30; height: 8; color: "#a98d4c" }

    // The covered box, its grain and the woven front: painted once.
    Canvas {
        anchors.fill: parent
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.fillStyle = "#1b1a19"
            c.beginPath()
            c.roundedRect(18, 20, 864, 278, 12, 12)
            c.fill()
            c.fillStyle = "#2b2a28"
            for (let y = 24; y < 292; y += 6)
                for (let x = 22; x < 876; x += 6) c.fillRect(x, y, 2, 2)
            c.fillStyle = "#0c0c0d"
            c.fillRect(34, 36, 832, 122)
            c.fillStyle = "#34322f"
            for (let row = 0; row < 30; ++row)
                for (let col = 0; col < 208; ++col) {
                    c.beginPath()
                    c.arc(36 + col * 4 + (row % 2) * 2, 38 + row * 4, 1.3, 0, 2 * Math.PI)
                    c.fill()
                }
        }
    }
    // Piping round the front, corner caps and feet.
    Rectangle {
        x: 34; y: 36; width: 832; height: 122; radius: 6
        color: "transparent"
        border { color: head.piping; width: 3 }
    }
    Repeater {
        model: [[20, 22], [852, 22], [20, 268], [852, 268]]
        Rectangle {
            required property var modelData
            x: modelData[0]; y: modelData[1]; width: 28; height: 28; radius: 8
            color: "#0b0b0b"
            border.color: "#6b6e73"
        }
    }
    Rectangle { x: 70; y: 298; width: 30; height: 8; radius: 3; color: "#0b0b0b" }
    Rectangle { x: 800; y: 298; width: 30; height: 8; radius: 3; color: "#0b0b0b" }

    // Our name, where a maker's stands.
    Rectangle {
        x: 330; y: 70; width: 240; height: 56; radius: 4
        color: "#101010"
        border.color: head.piping
        Legend { cx: 120; cy: 22; px: 24; color: "#ece9e2"; text: "AS Crown"; font.letterSpacing: 2 }
        Legend { cx: 120; cy: 44; px: 9; color: "#a9a69e"; text: "MASTER 100"; font.letterSpacing: 3 }
    }

    // The gold panel.
    Rectangle {
        x: 34; y: 170; width: 832; height: 100
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#c4a861" }
            GradientStop { position: 0.5; color: "#b99c55" }
            GradientStop { position: 1.0; color: "#a98d49" }
        }
        border { color: "#776130"; width: 2 }
    }

    Rocker {
        id: power
        objectName: "faceHeadPower"
        x: 66 - width / 2; y: 203
        lit: !head.bypassed
        activeFocusOnTab: true
        border.color: activeFocus ? "#ffffff" : "#6c6c6c"
        Accessible.role: Accessible.CheckBox
        Accessible.name: "Power (bypass)"
        Accessible.checked: lit
        Accessible.onPressAction: head.bypassClicked()
        Keys.onSpacePressed: head.bypassClicked()
        Keys.onReturnPressed: head.bypassClicked()
        MouseArea {
            anchors.fill: parent
            anchors.margins: -2
            onClicked: head.bypassClicked()
        }
    }
    Legend { cx: 66; cy: 256; text: "POWER" }
    Rocker { x: 108 - width / 2; y: 203 }
    Legend { cx: 108; cy: 256; text: "STANDBY" }

    Legend { cx: 188; cy: 213; px: 17; text: "AS Crown"; font.italic: true }
    Legend { cx: 188; cy: 233; text: "MASTER LEAD 100"; font.letterSpacing: 1 }

    Dial { cx: 290; param: "presence"; caption: "PRESENCE" }
    Dial { cx: 362; param: "bass"; caption: "BASS" }
    Dial { cx: 434; param: "middle"; caption: "MIDDLE" }
    Dial { cx: 506; param: "treble"; caption: "TREBLE" }
    Dial { cx: 594; param: "master"; caption: "MASTER" }
    Dial { cx: 674; param: "gain"; caption: "PRE-AMP" }

    Jack { cx: 748 }
    Jack { cx: 806 }
    Legend { cx: 748; cy: 195; px: 9; text: "LOW" }
    Legend { cx: 806; cy: 195; px: 9; text: "HIGH" }
    Legend { cx: 777; cy: 256; px: 9; text: "INPUT" }
}
