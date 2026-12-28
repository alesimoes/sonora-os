// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "chime" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "gain", "bright", "treble", "bass", "cut", "master"
    ]

    readonly property color ink: "#efe3c4"
    readonly property color line: "#a98a55"
    readonly property color trim: "#c9a96a"
    readonly property var figures: ["0", "", "", "", "", "5", "", "", "", "", "10"]

    objectName: "faceHeadChime"
    width: 900
    height: 314

    // A legend centred on (cx, cy).
    component Legend: Text {
        property real cx: 0
        property real cy: 0
        x: cx - width / 2
        y: cy - height / 2
        color: head.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1 }
    }
    component Header: Item {
        property real cx: 0
        property real span: 0
        property string text: ""
        Legend { cx: parent.cx; cy: 76; text: parent.text }
        Rectangle { x: parent.cx - parent.span / 2; y: 84; width: parent.span; height: 1; color: head.line }
    }
    component Dial: FaceKnob {
        property real cx: 0
        property string caption: ""
        face: head.face
        look: "pointer"
        size: 40
        x: cx - 20
        y: 100
        marks: head.figures
        markPx: 8
        markRadius: 30
        ink: head.ink
        Legend { cx: 20; cy: 59; text: parent.caption }
    }

    // The carrying handle and its two brass mounts.
    Rectangle { x: 360; y: 2; width: 180; height: 26; radius: 9; color: "transparent"; border { width: 9; color: "#0b0b0b" } }
    Rectangle { x: 346; y: 14; width: 30; height: 10; color: "#a98d4c" }
    Rectangle { x: 524; y: 14; width: 30; height: 10; color: "#a98d4c" }
    // Feet.
    Rectangle { x: 70; y: 296; width: 30; height: 10; radius: 3; color: "#0b0b0b" }
    Rectangle { x: 800; y: 296; width: 30; height: 10; radius: 3; color: "#0b0b0b" }

    // The covered shell, its grain painted once.
    Rectangle {
        x: 18; y: 20; width: 864; height: 278; radius: 12
        color: "#1b1a19"
        border { width: 2; color: "#000000" }
        Canvas {
            anchors { fill: parent; margins: 8 }
            onPaint: {
                const c = getContext("2d")
                c.fillStyle = "#2b2a28"
                for (let y = 0; y < height; y += 6)
                    for (let x = 0; x < width; x += 6) {
                        c.fillRect(x + 1, y + 1, 1.5, 1.5)
                        c.fillRect(x + 4, y + 4, 1.2, 1.2)
                    }
            }
        }
    }
    Repeater {
        model: [Qt.point(20, 22), Qt.point(852, 22), Qt.point(20, 268), Qt.point(852, 268)]
        Rectangle {
            required property point modelData
            x: modelData.x; y: modelData.y; width: 28; height: 28; radius: 8
            color: "#0b0b0b"
            border.color: "#6b6e73"
        }
    }

    // The name strip.
    Rectangle { x: 52; y: 34; width: 796; height: 26; color: "#171616"; border.color: head.trim }
    Legend {
        cx: 450; cy: 47
        text: "AS Chime  /  30"
        color: "#ece9e2"
        font { pixelSize: 14; letterSpacing: 3 }
    }

    // The control panel.
    Rectangle {
        x: 34; y: 66; width: 832; height: 108
        color: "#3a1716"
        border { width: 1.5; color: head.line }
    }

    // Input jacks: drawn only.
    Repeater {
        model: 2
        Item {
            required property int index
            Rectangle {
                x: 60; y: 93 + index * 40; width: 20; height: 20; radius: 10
                color: "#c9ccd1"
                border.color: "#4b4b4b"
                Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 4.5; color: "#0a0a0a" }
            }
            Legend { cx: 70; cy: index === 0 ? 84 : 164; text: "INPUT " + (index + 1); font.pixelSize: 8 }
        }
    }

    Header { cx: 275; span: 260; text: "BRILLIANT CHANNEL" }
    Dial { param: "gain"; cx: 170; caption: "VOLUME" }
    Dial { param: "treble"; cx: 275; caption: "TREBLE" }
    Dial { param: "bass"; cx: 380; caption: "BASS" }
    Header { cx: 549; span: 180; text: "OUTPUT" }
    Dial { param: "cut"; cx: 497; caption: "CUT" }
    Dial { param: "master"; cx: 601; caption: "MASTER" }

    FaceToggle {
        x: 659 - width / 2
        y: 120 - height / 2
        face: head.face
        param: "bright"
        mini: true
    }
    Legend { cx: 659; cy: 159; text: "BRIGHT"; font.pixelSize: 8 }

    // The pilot lamp: lit while the head plays.
    Rectangle {
        x: 683; y: 108; width: 24; height: 24; radius: 12
        color: "#9b9da1"
        Rectangle {
            anchors.centerIn: parent
            width: 18; height: 18; radius: 9
            color: head.bypassed ? "#4a1a17" : "#e0342a"
        }
    }

    // Standby: drawn only, no hover and no tab stop.
    Item {
        x: 742; y: 105
        Rectangle { y: 5; width: 20; height: 20; radius: 10; color: "#b9bcc0"; border.color: "#55585c" }
        Rectangle { x: 7; y: 0; width: 6; height: 17; radius: 3; color: "#9b9ea3" }
    }
    Legend { cx: 752; cy: 159; text: "STANDBY"; font.pixelSize: 8 }

    FaceToggle {
        x: 816 - width / 2
        y: 120 - height / 2
        face: head.face
        up: !head.bypassed
        hint: "Power: bypasses the amplifier"
        onFlipped: head.bypassClicked()
    }
    Legend { cx: 816; cy: 159; text: "MAINS"; font.pixelSize: 8 }

    // The band and the woven front.
    Rectangle { x: 34; y: 176; width: 832; height: 5; color: head.trim }
    Rectangle {
        x: 34; y: 182; width: 832; height: 102
        color: "#5a3a2a"
        border { width: 2; color: "#e8e1cc" }
        Canvas {
            anchors { fill: parent; margins: 2 }
            onPaint: {
                const c = getContext("2d")
                c.fillStyle = "#1a100b"
                for (let y = 0; y < height; y += 10)
                    for (let x = 0; x < width; x += 10) {
                        c.fillRect(x, y + 1.5, 5, 2)
                        c.fillRect(x + 5, y + 6.5, 5, 2)
                        c.fillRect(x + 6.5, y, 2, 5)
                        c.fillRect(x + 1.5, y + 5, 2, 5)
                    }
            }
        }
    }
}
