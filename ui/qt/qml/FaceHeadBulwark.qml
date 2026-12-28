// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "bulwark" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more.
//
// The panel reads as three rows, one a channel, under one set of column
// words: rhythm and lead share a tone stack, so the lead row has only its
// gain and master and says so where the others have tone knobs.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "channel", "gain", "bass", "middle", "treble", "master", "gain_2", "bass_2", "middle_2", "treble_2",
        "master_2", "gain_3", "master_3", "presence", "depth", "boost", "power"
    ]

    readonly property color ink: "#e6e7ea"
    readonly property color cap: "#c5c8cd"
    // Centres of the columns GAIN, BASS, MID, TREBLE, MASTER and of the rows.
    readonly property var columns: [300, 360, 420, 480, 540]
    readonly property var rows: [176, 222, 268]
    // Key, column, row and channels of every small knob.
    readonly property var knobs: [
        ["gain", 0, 0, [0]], ["bass", 1, 0, [0]], ["middle", 2, 0, [0]], ["treble", 3, 0, [0]],
        ["master", 4, 0, [0]],
        // The rhythm tone stack is the lead's too.
        ["gain_2", 0, 1, [1]], ["bass_2", 1, 1, [1, 2]], ["middle_2", 2, 1, [1, 2]], ["treble_2", 3, 1, [1, 2]],
        ["master_2", 4, 1, [1]], ["gain_3", 0, 2, [2]], ["master_3", 4, 2, [2]]
    ]

    objectName: "faceHeadBulwark"
    width: 900
    height: 314

    component Word: Text {
        property real cx: 0
        property real cy: 0
        x: cx - width / 2
        y: cy - height / 2
        color: head.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1 }
    }

    // Shell and feet.
    Rectangle {
        x: 18; y: 20; width: 864; height: 278; radius: 12
        color: "#1b1a19"
        border { color: "#000000"; width: 2 }
    }
    Repeater {
        model: [70, 800]
        Rectangle { required property int modelData; x: modelData; y: 298; width: 30; height: 8; radius: 3; color: "#0b0b0b" }
    }
    // The grille: a perforated sheet, painted once.
    Canvas {
        x: 34; y: 34; width: 832; height: 84
        onPaint: {
            const c = getContext("2d")
            c.fillStyle = "#0c0c0d"
            c.fillRect(0, 0, width, height)
            c.fillStyle = "#55585e"
            for (let row = 0; row * 7 < height; ++row) {
                for (let px = (row % 2) * 4; px < width; px += 8) {
                    c.beginPath()
                    c.arc(px + 2, row * 7 + 3, 1.7, 0, 2 * Math.PI)
                    c.fill()
                }
            }
        }
    }
    Rectangle {
        x: 330; y: 48; width: 240; height: 56; radius: 4
        color: "#101010"
        border { color: head.cap; width: 1.5 }
        Word { cx: 120; cy: 22; text: "AS Bulwark"; color: "#ece9e2"; font.pixelSize: 24; font.letterSpacing: 2 }
        Word { cx: 120; cy: 44; text: "THREE CHANNEL 120"; color: "#a9a69e"; font.pixelSize: 9; font.letterSpacing: 3 }
    }

    // The control panel.
    Rectangle {
        x: 34; y: 126; width: 832; height: 166; radius: 3
        color: "#17181a"
        border { color: "#8c9096"; width: 1.5 }
    }

    Word { cx: 64; cy: 152; text: "POWER" }
    FaceToggle {
        objectName: "faceBulwarkPower"
        face: head.face
        x: 64 - width / 2; y: 168
        up: !head.bypassed
        upLabel: "ON"; downLabel: "OFF"
        ink: head.ink
        hint: "Power: bypasses the amplifier"
        onFlipped: head.bypassClicked()
    }
    Word { cx: 118; cy: 152; text: "OUTPUT" }
    FaceToggle {
        face: head.face
        param: "power"
        x: 118 - width / 2; y: 168
        upLabel: "HALF"; downLabel: "FULL"
        ink: head.ink
    }

    // The channel, a button at the head of each row.
    Word { cx: 214; cy: 142; text: "CHANNEL" }
    Repeater {
        model: ["CLEAN", "RHYTHM", "LEAD"]
        Rectangle {
            id: button
            required property int index
            required property string modelData
            readonly property bool held: head.face.now("channel").step === index
            objectName: "faceBulwarkChannel_" + index
            x: 162; y: head.rows[index] - height / 2
            width: 104; height: 28; radius: 3
            visible: head.face.has("channel")
            color: held ? "#ffb02e" : "#0d0d0e"
            border { color: activeFocus ? "#5aa9e6" : "#8c9096"; width: activeFocus ? 2 : 1 }
            activeFocusOnTab: true
            Accessible.role: Accessible.RadioButton
            Accessible.name: "Channel " + modelData.toLowerCase()
            Accessible.checked: held
            Accessible.onPressAction: head.face.pick("channel", index)
            Keys.onSpacePressed: head.face.pick("channel", index)
            Rectangle {
                x: 9; anchors.verticalCenter: parent.verticalCenter
                width: 8; height: 8; radius: 4
                color: button.held ? "#e0342a" : "#3a1a18"
            }
            Word {
                cx: 60; cy: 14
                text: "CH " + (button.index + 1) + " " + button.modelData
                color: button.held ? "#111111" : "#8c9096"
                font.letterSpacing: 0
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: head.face.pick("channel", button.index)
            }
        }
    }

    Repeater {
        model: ["GAIN", "BASS", "MID", "TREBLE", "MASTER"]
        Word {
            required property int index
            required property string modelData
            cx: head.columns[index]; cy: 142
            text: modelData
        }
    }
    Repeater {
        model: head.knobs
        FaceKnob {
            required property var modelData
            face: head.face
            param: modelData[0]
            channels: modelData[3]
            x: head.columns[modelData[1]] - size / 2
            y: head.rows[modelData[2]] - size / 2
            size: 30
            look: "cap"
            capColour: head.cap
            pointerColour: "#101113"
        }
    }
    Word {
        cx: 420; cy: head.rows[2]
        text: "TONE SHARED WITH RHYTHM"
        color: "#a9a69e"
        font.pixelSize: 9
    }

    Word { cx: 612; cy: 180; text: "BOOST" }
    FaceToggle {
        face: head.face
        param: "boost"
        // The clean channel has no stage to add; a touch there changes no channel.
        idle: head.face.channelIdle([1, 2])
        x: 612 - width / 2; y: 192
        upLabel: "ON"; downLabel: "OFF"
        ink: head.ink
    }
    Word { cx: 680; cy: 190; text: "PRESENCE" }
    FaceKnob {
        face: head.face
        param: "presence"
        x: 680 - size / 2; y: 222 - size / 2
        size: 40
        look: "cap"
        capColour: head.cap
        pointerColour: "#101113"
    }
    Word { cx: 752; cy: 190; text: "DEPTH" }
    FaceKnob {
        face: head.face
        param: "depth"
        x: 752 - size / 2; y: 222 - size / 2
        size: 40
        look: "cap"
        capColour: head.cap
        pointerColour: "#101113"
    }

    // Drawn, not a control.
    Word { cx: 826; cy: 190; text: "INPUT" }
    Rectangle {
        x: 812; y: 208; width: 28; height: 28; radius: 14
        color: "#d6d4cf"
        border { color: "#55585b"; width: 2 }
        Rectangle { anchors.centerIn: parent; width: 11; height: 11; radius: 6; color: "#0b0b0b" }
    }
}
