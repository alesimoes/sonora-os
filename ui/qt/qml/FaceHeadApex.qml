// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "apex" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more.
//
// A dark mesh front over a cream panel. The circuit has three whole channels,
// so the panel has a row for each, its channel button at the head of the row;
// resonance, which they share, and the power switch stand to the right.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "channel", "gain", "bass", "middle", "treble", "presence", "master", "gain_2", "bass_2", "middle_2",
        "treble_2", "presence_2", "master_2", "gain_3", "bass_3", "middle_3", "treble_3", "presence_3",
        "master_3", "depth"
    ]
    readonly property color ink: "#131210"
    readonly property var columns: ["GAIN", "LOW", "MID", "HIGH", "PRESENCE", "VOLUME"]
    readonly property var stems: ["gain", "bass", "middle", "treble", "presence", "master"]
    readonly property var suffixes: ["", "_2", "_3"]
    readonly property var lamps: ["#4fc06a", "#4aa3e0", "#e0342a"]
    function columnX(i) { return 176 + 86 * i }
    function rowY(channel) { return 144 + 54 * channel }

    objectName: "faceHeadApex"
    width: 900
    height: 314

    component Legend: Text {
        property real cx: 0
        x: cx - width / 2
        color: head.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1 }
    }

    // Shell and front.
    Rectangle {
        x: 18; y: 8; width: 864; height: 302; radius: 12
        color: "#1b1a19"; border.color: "#000000"; border.width: 2
    }
    Rectangle {
        x: 34; y: 20; width: 832; height: 70; radius: 6
        color: "#141415"; border.color: "#d9d5c8"; border.width: 3
        clip: true
        Grid {
            x: 5; y: 5; columns: 102; spacing: 4
            Repeater {
                model: 102 * 8
                Rectangle { width: 4; height: 4; radius: 2; color: "#404145" }
            }
        }
    }
    Rectangle {
        x: 330; y: 27; width: 240; height: 56; radius: 4
        color: "#101010"; border.color: "#d9d5c8"; border.width: 1.5
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 6
            text: "AS Apex"
            color: "#ece9e2"
            font { family: Theme.fontFamily; pixelSize: 24; weight: Font.Bold; letterSpacing: 2 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 38
            text: "THREE CHANNEL 100"
            color: "#a9a69e"
            font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 3 }
        }
    }

    // The panel.
    Rectangle {
        x: 34; y: 98; width: 832; height: 204; radius: 2
        color: "#d9d5c8"; border.color: "#6f6b60"; border.width: 1.5
    }
    Legend { cx: 82; y: 104; text: "CHANNEL" }
    Repeater {
        model: head.columns
        Legend {
            required property int index
            required property string modelData
            cx: head.columnX(index); y: 104; text: modelData
        }
    }

    Item {
        objectName: "face_channel"
        visible: head.face.has("channel")
        Repeater {
            model: 3
            Rectangle {
                id: button
                required property int index
                readonly property bool on: head.face.now("channel").step === index
                objectName: "faceButton_channel_" + index
                x: 58; y: head.rowY(index) - 13; width: 48; height: 26; radius: 3
                color: on ? "#1b1a19" : "#eceef1"
                border.color: "#3a3c40"
                Accessible.role: Accessible.RadioButton
                Accessible.name: "Channel " + (index + 1)
                Accessible.checked: on
                activeFocusOnTab: true
                Keys.onSpacePressed: head.face.pick("channel", index)
                Text {
                    x: 5
                    anchors.verticalCenter: parent.verticalCenter
                    text: "CH " + (button.index + 1)
                    color: button.on ? "#ffffff" : "#5d5a53"
                    font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
                }
                Rectangle {
                    x: 34; width: 9; height: 9; radius: 4.5
                    anchors.verticalCenter: parent.verticalCenter
                    color: head.lamps[button.index]
                    opacity: button.on ? 1 : 0.25
                    border.color: "#222222"
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: head.face.pick("channel", button.index)
                }
            }
        }
    }

    Repeater {
        model: 3 * 6
        FaceKnob {
            required property int index
            readonly property int channel: Math.floor(index / 6)
            face: head.face
            param: head.stems[index % 6] + head.suffixes[channel]
            channels: [channel]
            look: "cap"
            capColour: "#3a3a3d"
            size: 34
            x: head.columnX(index % 6) - size / 2
            y: head.rowY(channel) - size / 2
        }
    }

    Legend { cx: 718; y: 156; text: "RESONANCE" }
    FaceKnob {
        face: head.face
        param: "depth"
        look: "cap"
        capColour: "#3a3a3d"
        size: 46
        x: 718 - size / 2; y: 198 - size / 2
    }

    Legend { cx: 816; y: 136; text: "POWER" }
    FaceToggle {
        face: head.face
        x: 816 - width / 2; y: 154
        up: !head.bypassed
        upLabel: "ON"
        downLabel: "OFF"
        ink: head.ink
        hint: "Power (bypass)"
        onFlipped: head.bypassClicked()
    }
}
