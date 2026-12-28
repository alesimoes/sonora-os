// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "anvil" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more.
//
// A tread-plate front carrying the rear panel's three switches (a real one
// has them behind), over a black strip of two channel rows. No standby: it
// would do nothing.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "channel", "gain", "bass", "middle", "treble", "presence", "master", "gain_2", "bass_2", "middle_2",
        "treble_2", "presence_2", "master_2", "rectifier", "tubes", "mode"
    ]
    readonly property color ink: "#e4e4e0"
    readonly property var columns: ["MASTER", "PRESENCE", "BASS", "MID", "TREBLE", "GAIN"]
    readonly property var ids: ["master", "presence", "bass", "middle", "treble", "gain"]

    objectName: "faceHeadAnvil"
    width: 900
    height: 314

    component Word: Text {
        property real cx
        property real cy
        x: cx - width / 2
        y: cy - height / 2
        color: head.ink
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 0.6 }
    }

    component Lamp: Rectangle {
        property bool lit: false
        property color glow: "#ff5247"
        width: 9; height: 9; radius: 4.5
        color: lit ? glow : "#3a2a28"
        border.color: "#000000"
    }

    // A rear switch: its caption to the left, the lever and its two words.
    component RearSwitch: Item {
        id: rear
        property string param
        property string caption
        property string upWord
        property string downWord
        property real toggleX
        height: 84
        Word { cx: rear.toggleX - 70; cy: 42; text: rear.caption }
        FaceToggle {
            x: rear.toggleX - width / 2
            face: head.face
            param: rear.param
            mini: true
            labelPx: 9
            ink: head.ink
            upLabel: rear.upWord
            downLabel: rear.downWord
        }
    }

    Rectangle {
        x: 18; y: 20; width: 864; height: 278; radius: 10
        color: "#1b1c1e"
        border.color: "#000000"
    }

    // Raised bars turned alternately, our own spacing.
    Rectangle {
        x: 34; y: 36; width: 832; height: 120
        color: "#8f949a"
        border { color: "#5d6167"; width: 3 }
        clip: true
        Repeater {
            model: 46 * 6
            Rectangle {
                required property int index
                readonly property int column: index % 46
                readonly property int row: Math.floor(index / 46)
                x: 5 + column * 18
                y: 9 + row * 19
                width: 13; height: 3.5; radius: 1.75
                rotation: (column + row) % 2 === 0 ? 45 : -45
                color: "#c3c8ce"
                border.color: "#74787e"
            }
        }
    }
    Repeater {
        model: [[46, 48], [854, 48], [46, 144], [854, 144]]
        Rectangle {
            required property var modelData
            x: modelData[0] - 4; y: modelData[1] - 4
            width: 8; height: 8; radius: 4
            color: "#d7dade"
            border.color: "#4a4d52"
        }
    }

    Rectangle {
        x: 220; y: 46; width: 460; height: 102; radius: 4
        color: "#17181b"
        border.color: "#3c3f45"
        Word { cx: 230; cy: 9; text: "REAR PANEL"; color: "#a9a69e" }
    }
    RearSwitch {
        y: 61; param: "rectifier"; caption: "RECTIFIER"; upWord: "TUBE"; downWord: "SILICON"; toggleX: 328
    }
    RearSwitch {
        y: 61; param: "tubes"; caption: "POWER TUBES"; upWord: "EL34"; downWord: "6L6"; toggleX: 484
    }
    RearSwitch {
        y: 61; param: "mode"; caption: "MODE"; upWord: "MODERN"; downWord: "VINTAGE"; toggleX: 620
    }

    Rectangle {
        x: 34; y: 164; width: 832; height: 110
        color: "#121213"
        border { color: "#77777a"; width: 1.5 }
    }

    FaceToggle {
        x: 66 - width / 2; y: 221 - height / 2
        face: head.face
        up: !head.bypassed
        mini: true
        labelPx: 9
        ink: head.ink
        upLabel: "ON"
        downLabel: "OFF"
        hint: "Power: bypass the amplifier"
        onFlipped: head.bypassClicked()
    }
    Lamp { x: 98; y: 217; lit: !head.bypassed }

    Word { cx: 208; cy: 212; text: "AS Anvil"; font.pixelSize: 19; font.letterSpacing: 1 }
    Word { cx: 208; cy: 235; text: "DUAL CHANNEL 100"; font.pixelSize: 8 }

    // Up is channel 2: the choice's second step.
    Word { cx: 310; cy: 172; text: "CHANNEL" }
    FaceToggle {
        x: 310 - width / 2; y: 223 - height / 2
        face: head.face
        param: "channel"
        up: head.face.now("channel").step >= 1
        mini: true
        labelPx: 9
        ink: head.ink
        upLabel: "2"
        downLabel: "1"
    }

    // The upper row is channel 1, the lower channel 2; a lamp says which plays.
    Lamp { x: 344; y: 186; glow: "#ffb02e"; lit: head.face.now("channel").step === 0 }
    Lamp { x: 344; y: 244; lit: head.face.now("channel").step >= 1 }
    Word { cx: 363; cy: 191; text: "1" }
    Word { cx: 363; cy: 249; text: "2" }

    Repeater {
        model: 6
        Word {
            required property int index
            cx: 395 + index * 66
            cy: 219
            text: head.columns[index]
        }
    }
    Repeater {
        model: 12
        FaceKnob {
            required property int index
            readonly property int column: index % 6
            readonly property bool second: index >= 6
            x: 395 + column * 66 - width / 2
            y: (second ? 248 : 190) - height / 2
            face: head.face
            param: head.ids[column] + (second ? "_2" : "")
            look: "cap"
            capColour: "#b8bcc0"
            size: 32
        }
    }

    Rectangle {
        x: 806 - width / 2; y: 221 - height / 2
        width: 24; height: 24; radius: 12
        color: "#c9ccd0"
        border.color: "#4a4d52"
        Rectangle {
            anchors.centerIn: parent
            width: 11; height: 11; radius: 5.5
            color: "#08080a"
        }
    }
    Word { cx: 806; cy: 249; text: "INPUT" }
}
