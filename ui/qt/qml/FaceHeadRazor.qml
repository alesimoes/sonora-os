// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "razor" head's front: shell, name plate and control panel, 900 wide
// (docs/design/classic-heads). FaceplateHeads.qml puts it over the shelf with
// the controls every head shares. `keys`: what this panel has a control for,
// and all of what the head's circuit reads (ADR-0417 section 4), no more; so
// the design's standby rocker, which would do nothing, is not drawn.
import QtQuick
import Sonora

Item {
    id: head
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var keys: [
        "channel", "gain", "bright", "crunch", "gain_2", "bass", "middle", "treble", "master", "master_2",
        "depth", "presence"
    ]
    readonly property color ink: "#101113"
    readonly property color line: "#6c6f74"
    readonly property color trim: "#9fa2a8"
    readonly property bool lead: face.now("channel").step >= 1

    objectName: "faceHeadRazor"
    width: 900
    height: 314

    component Legend: Text {
        property real cx
        property real cy
        property int px: 8
        x: cx - width / 2
        y: cy - height / 2
        color: "#101113"
        font { family: Theme.fontFamily; pixelSize: px; weight: Font.Bold; letterSpacing: 0.4 }
    }

    component Header: Item {
        id: hd
        property real cx
        property real span
        property string text
        Legend { cx: hd.cx; cy: 180; px: 10; text: hd.text }
        Rectangle { x: hd.cx - hd.span / 2; y: 187; width: hd.span; height: 1; color: "#6c6f74" }
    }

    component Dial: Item {
        id: dl
        required property FaceBridge face
        property real cx
        property string param
        property string legend
        property int px: 10
        property var channels: []
        FaceKnob {
            channels: dl.channels
            face: dl.face
            param: dl.param
            look: "cap"
            capColour: "#161514"
            size: 40
            x: dl.cx - 20
            y: 201
            marks: ["0", "", "", "", "", "5", "", "", "", "", "10"]
            markPx: 7
            markRadius: 28
            ink: "#101113"
        }
        Legend {
            cx: dl.cx; cy: 261; px: dl.px; text: dl.legend; visible: dl.face.has(dl.param)
            opacity: dl.face.channelIdle(dl.channels) ? 0.4 : 1
        }
    }

    // A small square push button: in (dark) at step 1 or more.
    component Push: Item {
        id: pb
        required property FaceBridge face
        property string param
        property real cx
        property real cy
        readonly property bool down: pb.face.now(param).step >= 1
        property var channels: []
        readonly property bool idle: pb.face.channelIdle(channels)
        objectName: "faceToggle_" + param
        x: cx - 12
        y: cy - 14
        width: 24
        height: 28
        visible: pb.face.has(param)
        Accessible.role: Accessible.CheckBox
        Accessible.name: pb.face.spec(param).name
        Accessible.checked: down
        Rectangle {
            objectName: "faceDrawing"
            opacity: pb.idle ? 0.32 : 1
            anchors.centerIn: parent
            width: 18; height: 14; radius: 1
            color: pb.down ? "#8d9096" : "#eceef1"
            border.color: "#3a3c40"
            Rectangle { anchors.centerIn: parent; width: 12; height: 8; color: "#5d6066"; visible: pb.down }
        }
        MouseArea {
            id: press
            objectName: "faceToggleArea_" + pb.param
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: (m) => {
                pb.face.wakeChannel(pb.channels)
                if (m.modifiers & Qt.AltModifier) pb.face.reset(pb.param)
                else pb.face.pick(pb.param, pb.down ? 0 : 1)
            }
        }
        Tip {
            scale: 1 / pb.face.drawScale
            transformOrigin: Item.Top
            text: pb.face.hint(pb.param)
            shown: press.containsMouse
            delay: 500
        }
    }

    component Lamp: Rectangle {
        property real cx
        property real cy
        property real r: 4
        property bool lit
        x: cx - r - 3
        y: cy - r - 3
        width: 2 * (r + 3); height: width; radius: width / 2
        color: "#9b9da1"
        Rectangle {
            anchors.centerIn: parent
            width: 2 * parent.r; height: width; radius: width / 2
            color: parent.lit ? "#ff4436" : "#4c1a16"
        }
    }

    // Carry handle, cabinet and feet.
    Rectangle { x: 360; y: 2; width: 180; height: 20; radius: 9; color: "transparent"
                border { color: "#0b0b0b"; width: 9 } }
    Rectangle { x: 346; y: 12; width: 30; height: 10; color: "#a98d4c" }
    Rectangle { x: 524; y: 12; width: 30; height: 10; color: "#a98d4c" }
    Rectangle { x: 18; y: 18; width: 864; height: 288; radius: 12; color: "#121213"; border { color: "#000000"; width: 2 } }
    Repeater {
        model: [[20, 20], [852, 20], [20, 276], [852, 276]]
        Rectangle {
            required property var modelData
            x: modelData[0]; y: modelData[1]; width: 28; height: 28; radius: 8
            color: "#0b0b0b"; border.color: "#6b6e73"
        }
    }
    Repeater {
        model: [70, 800]
        Rectangle { required property int modelData; x: modelData; y: 306; width: 30; height: 8; radius: 3; color: "#0b0b0b" }
    }

    // Grille mesh.
    Item {
        x: 34; y: 36; width: 832; height: 122
        clip: true
        Repeater {
            model: 104
            Rectangle { required property int index; x: index * 8 + 3; width: 2; height: 122; color: "#3a3b3e" }
        }
        Repeater {
            model: 15
            Rectangle { required property int index; y: index * 8 + 3; width: 832; height: 2; color: "#3a3b3e" }
        }
    }
    Rectangle { x: 34; y: 36; width: 832; height: 122; radius: 6; color: "transparent"
                border { color: head.trim; width: 3 } }

    // Name plate.
    Rectangle { x: 330; y: 70; width: 240; height: 56; radius: 4; color: "#101010"
                border { color: head.trim; width: 1.5 } }
    Legend { cx: 450; cy: 91; px: 24; color: "#ece9e2"; text: "AS Razor" }
    Legend { cx: 450; cy: 114; px: 9; color: "#a9a69e"; font.letterSpacing: 3; text: "HIGH-GAIN 120" }

    // The brushed panel.
    Rectangle {
        x: 30; y: 170; width: 840; height: 108; radius: 3
        border.color: head.line
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#d8dadd" }
            GradientStop { position: 0.5; color: "#c9cbce" }
            GradientStop { position: 1.0; color: "#b8babe" }
        }
    }

    // Inputs: drawn only.
    Legend { cx: 56; cy: 188; text: "IN HIGH" }
    Legend { cx: 56; cy: 265; text: "IN LOW" }
    Repeater {
        model: [204, 244]
        Rectangle {
            required property int modelData
            x: 46; y: modelData - 10; width: 20; height: 20; radius: 10
            color: "#c9cbce"; border { color: "#4b4b4b"; width: 2 }
            Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 4.5; color: "#0a0a0a" }
        }
    }

    Legend { cx: 101; cy: 195; text: "CHANNEL" }
    Push { face: head.face; param: "channel"; cx: 101; cy: 218 }
    Lamp { cx: 101; cy: 246; lit: head.lead }
    Legend { cx: 101; cy: 265; text: head.lead ? "LEAD" : "RHYTHM" }

    // Channel 1 is the rhythm channel, 2 the lead; the lit mark plays.
    Header { cx: 154; span: 62 }
    FaceHeadPartsChannelMark {
        face: head.face; channels: [0]; text: "CH 1 RHYTHM"; cx: 154; cy: 179; ink: head.ink
    }
    Dial { face: head.face; cx: 154; param: "gain"; legend: "PRE"; channels: [0] }
    Push { face: head.face; param: "bright"; cx: 207; cy: 205; channels: [0] }
    Legend { cx: 207; cy: 224; text: "BRIGHT"; opacity: head.lead ? 0.4 : 1 }
    Push { face: head.face; param: "crunch"; cx: 207; cy: 244; channels: [0] }
    Legend { cx: 207; cy: 265; text: "CRUNCH"; opacity: head.lead ? 0.4 : 1 }
    Header { cx: 260; span: 62 }
    FaceHeadPartsChannelMark {
        face: head.face; channels: [1, 2]; text: "CH 2 LEAD"; cx: 260; cy: 179; ink: head.ink
    }
    Dial { face: head.face; cx: 260; param: "gain_2"; legend: "PRE"; channels: [1, 2] }

    Header { cx: 384; span: 170; text: "EQUALISER" }
    Dial { face: head.face; cx: 325; param: "bass"; legend: "LOW" }
    Dial { face: head.face; cx: 384; param: "middle"; legend: "MID" }
    Dial { face: head.face; cx: 443; param: "treble"; legend: "HIGH" }

    Header { cx: 541; span: 116; text: "POST" }
    Dial { face: head.face; cx: 512; param: "master"; legend: "CH 1"; channels: [0] }
    Dial { face: head.face; cx: 571; param: "master_2"; legend: "CH 2"; channels: [1, 2] }

    Header { cx: 672; span: 118; text: "POWER AMP" }
    Dial { face: head.face; cx: 643; param: "depth"; legend: "RESONANCE"; px: 9 }
    Dial { face: head.face; cx: 705; param: "presence"; legend: "PRESENCE"; px: 9 }

    // Power is the insert's bypass.
    Item {
        id: power
        objectName: "faceToggle_host"
        x: 789; y: 203; width: 24; height: 36
        Accessible.role: Accessible.CheckBox
        Accessible.name: "Power (bypass)"
        Accessible.checked: !head.bypassed
        Accessible.onPressAction: head.bypassClicked()
        activeFocusOnTab: true
        Keys.onSpacePressed: head.bypassClicked()
        Keys.onReturnPressed: head.bypassClicked()
        Rectangle {
            x: 2; y: 2; width: 20; height: 32; radius: 2
            color: "#0c0c0c"; border.color: power.activeFocus ? "#ffffff" : "#6c6c6c"
            Rectangle { x: 2; y: head.bypassed ? 16 : 2; width: 16; height: 14
                        color: head.bypassed ? "#33302d" : "#8e2a22" }
        }
        MouseArea {
            objectName: "faceToggleArea_host"
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: head.bypassClicked()
        }
    }
    Legend { cx: 801; cy: 259; text: "POWER" }
    Lamp { cx: 841; cy: 221; r: 5; lit: !head.bypassed }
}
