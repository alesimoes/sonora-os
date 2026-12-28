// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "forge" head's front: shell, name plate and control panel, 900 wide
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
        "channel", "gain", "bass", "middle", "treble", "master", "gain_2", "bass_2", "middle_2", "treble_2",
        "master_2", "notch", "bright", "boost", "presence", "depth"
    ]

    readonly property color ink: "#eeeeea"
    readonly property color line: "#8d8d89"
    readonly property color trim: "#c5c8cd"
    // The lead channel is the choice's first step.
    readonly property bool lead: face.now("channel").step === 0

    readonly property var leadChannel: [0]
    readonly property var cleanChannel: [1, 2]

    objectName: "faceHeadForge"
    width: 900
    height: 314

    // An inline component sees none of this file's ids: these two use none.
    component Legend: Text {
        property real cx
        property real base
        x: cx - width / 2
        y: base - baselineOffset
        color: "#eeeeea"
        font { family: Theme.fontFamily; pixelSize: 8; weight: Font.Bold }
    }
    component Jack: Rectangle {
        property real cx
        x: cx - 10
        y: 211
        width: 20
        height: 20
        radius: 10
        color: "#d6d4cf"
        border.color: "#4b4b4b"
        Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 4.5; color: "#0a0a0a" }
    }

    // Handle, covered box, corner caps and feet.
    Rectangle { x: 360; y: 2; width: 180; height: 20; radius: 9; color: "transparent"
                border { color: "#0b0b0b"; width: 8 } }
    Rectangle { x: 346; y: 14; width: 30; height: 10; color: "#a98d4c" }
    Rectangle { x: 524; y: 14; width: 30; height: 10; color: "#a98d4c" }
    Rectangle { x: 18; y: 20; width: 864; height: 278; radius: 12; color: "#1b1a19"
                border { color: "#000000"; width: 2 } }
    Repeater {
        model: [[20, 22], [852, 22], [20, 268], [852, 268]]
        Rectangle {
            required property var modelData
            x: modelData[0]; y: modelData[1]; width: 28; height: 28; radius: 8
            color: "#0b0b0b"
            border.color: "#6b6e73"
        }
    }
    Repeater {
        model: [70, 800]
        Rectangle { required property int modelData; x: modelData; y: 298; width: 30; height: 8; radius: 3
                    color: "#0b0b0b" }
    }

    // The front: open lozenges of expanded metal, painted once.
    Rectangle { x: 34; y: 36; width: 832; height: 122; radius: 6; color: "#0b0b0c" }
    Canvas {
        x: 34
        y: 36
        width: 832
        height: 122
        onPaint: {
            const c = getContext("2d")
            c.strokeStyle = "#2c2d30"
            c.lineWidth = 3
            for (let y = 0; y < height; y += 18)
                for (let x = 0; x < width; x += 26) {
                    c.beginPath()
                    c.moveTo(x, y + 9)
                    c.lineTo(x + 13, y)
                    c.lineTo(x + 26, y + 9)
                    c.lineTo(x + 13, y + 18)
                    c.closePath()
                    c.stroke()
                }
        }
    }
    Rectangle { x: 34; y: 36; width: 832; height: 122; radius: 6; color: "transparent"
                border { color: head.trim; width: 3 } }
    Rectangle { x: 330; y: 68; width: 240; height: 56; radius: 4; color: "#101010"
                border { color: head.trim; width: 1.5 } }
    Legend { cx: 450; base: 94; text: "AS Forge"; color: "#ece9e2"
             font { pixelSize: 24; letterSpacing: 2 } }
    Legend { cx: 450; base: 114; text: "TWO CHANNEL"; color: "#a9a69e"
             font { pixelSize: 9; letterSpacing: 3 } }

    // The control panel.
    Rectangle { x: 34; y: 164; width: 832; height: 115; color: "#0e0e0f"
                border { color: head.line; width: 1.5 } }

    FaceToggle {
        face: head.face
        mini: true
        up: !head.bypassed
        hint: "Power: off bypasses the amplifier"
        x: 56 - width / 2
        y: 219 - height / 2
        onFlipped: head.bypassClicked()
    }
    Legend { cx: 56; base: 259; text: "POWER" }
    // Standby: drawn, not a parameter.
    Rectangle { x: 84; y: 203; width: 20; height: 32; radius: 2; color: "#0c0c0c"; border.color: "#6c6c6c"
                Rectangle { x: 2; y: 2; width: 16; height: 14; color: "#8e2a22" } }
    Legend { cx: 94; base: 259; text: "STANDBY" }
    Legend { cx: 152; base: 216; text: "AS Forge"; font { pixelSize: 13; italic: true } }
    Legend { cx: 152; base: 232; text: "TWO CHANNEL"; font { pixelSize: 7; letterSpacing: 1 } }

    // [parameter, caption, centre, size, channels]
    Repeater {
        model: [["presence", "PRESENCE", 218, 32, []], ["depth", "FOUNDATION", 278, 32, []],
            ["master_2", "MASTER", 330, 28, [1, 2]], ["bass_2", "BASS", 378, 28, [1, 2]],
            ["middle_2", "MIDDLE", 426, 28, [1, 2]], ["treble_2", "TREBLE", 474, 28, [1, 2]],
            ["gain_2", "GAIN 2", 522, 28, [1, 2]], ["master", "MASTER", 578, 28, [0]],
            ["treble", "TREBLE", 626, 28, [0]], ["middle", "MIDDLE", 674, 28, [0]], ["bass", "BASS", 722, 28, [0]],
            ["gain", "GAIN 1", 770, 28, [0]]]
        Item {
            id: dial
            required property var modelData
            FaceKnob {
                face: head.face
                param: dial.modelData[0]
                channels: dial.modelData[4]
                size: dial.modelData[3]
                look: "cap"
                capColour: "#3a3b3e"
                ink: head.ink
                marks: ["", "", "", "", ""]
                markRadius: size * 0.5 + 5
                x: dial.modelData[2] - size / 2
                y: 214 - size / 2
            }
            Legend {
                cx: dial.modelData[2]; base: 245; text: dial.modelData[1]
                opacity: head.face.channelIdle(dial.modelData[4]) ? 0.4 : 1
            }
        }
    }
    Legend { cx: 426; base: 178; text: "CLEAN / RHYTHM"; font { pixelSize: 10; letterSpacing: 1 } }
    Rectangle { x: 311; y: 182; width: 230; height: 1; color: head.line }
    Legend { cx: 674; base: 178; text: "LEAD / CRUNCH"; font { pixelSize: 10; letterSpacing: 1 } }
    Rectangle { x: 559; y: 182; width: 230; height: 1; color: head.line }
    FaceHeadPartsChannelMark { face: head.face; channels: head.cleanChannel; text: "CH 2"; cx: 354; cy: 175 }
    FaceHeadPartsChannelMark { face: head.face; channels: head.leadChannel; text: "CH 1"; cx: 602; cy: 175 }

    // The pull switches of the real unit, as latching buttons under their knobs:
    // [parameter, caption, centre, channels]. SELECT pulled out is the lead channel.
    Repeater {
        model: [["notch", "NOTCH", 426, [1, 2]], ["bright", "BRIGHT", 474, [1, 2]], ["boost", "BOOST", 578, [0]],
            ["channel", "SELECT", 770, []]]
        Item {
            id: pull
            required property var modelData
            readonly property string param: modelData[0]
            readonly property bool lit: param === "channel" ? head.lead : head.face.now(param).step === 1
            readonly property var channels: modelData[3]
            readonly property bool idle: head.face.channelIdle(channels)
            function flip() {
                head.face.wakeChannel(channels)
                head.face.pick(param, param === "channel" ? (lit ? 1 : 0) : (lit ? 0 : 1))
            }
            objectName: "faceToggle_" + param
            visible: head.face.has(param)
            x: modelData[2] - 17
            y: 249
            width: 34
            height: 25
            activeFocusOnTab: true
            Accessible.role: Accessible.CheckBox
            Accessible.name: head.face.spec(param).name
            Accessible.checked: lit
            Accessible.onPressAction: flip()
            Keys.onSpacePressed: flip()
            Rectangle {
                objectName: "faceDrawing"
                opacity: pull.idle ? 0.32 : 1
                x: 8
                y: 1
                width: 18
                height: 13
                radius: 1
                color: pull.lit ? "#8d9096" : "#eceef1"
                border.color: pull.activeFocus ? "#5aa9e6" : "#3a3c40"
                border.width: pull.activeFocus ? 2 : 1
            }
            Legend { cx: 17; base: 23; text: pull.modelData[1]; opacity: pull.idle ? 0.4 : 1 }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: (m) => {
                    if (m.modifiers & Qt.AltModifier) {
                        head.face.wakeChannel(pull.channels)
                        head.face.reset(pull.param)
                    } else pull.flip()
                }
            }
            Tip {
                scale: 1 / head.face.drawScale
                transformOrigin: Item.Top
                text: head.face.hint(pull.param)
                shown: area.containsMouse
                delay: 500
            }
        }
    }

    Jack { cx: 808 }
    Jack { cx: 848 }
    Legend { cx: 808; base: 248; text: "LOW" }
    Legend { cx: 848; base: 248; text: "HIGH" }
    Legend { cx: 828; base: 198; text: "INPUTS" }
}
