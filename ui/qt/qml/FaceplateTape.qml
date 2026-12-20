// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Tape: the faceplate of our tape machine (plugins/native/tape), drawn as
// the front of a two-track mastering recorder: a charcoal panel, the reel
// deck with its tape path over the heads on the left, a backlit meter bridge
// with the record (input) and repro (output) meters in the middle, the name,
// the IN switch and the oversampling selector on the right, and one row of
// controls under it all, grouped as the machine is: levels, heads, tape
// motion. Every control is a parameter of the plug-in; the two lamps only
// tell what is true (in circuit, motion on). The pictures are ours, drawn
// from scratch. No transport buttons: the plug-in has none and a button that
// moves nothing would lie. The reels are still: a turning picture would
// redraw all the time for nothing the audio does.
import QtQuick
import Sonora

FacePanel {
    id: tape
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: ["drive", "output", "bump", "wow", "flutter", "motion", "speed", "eq", "quality", "voicing"]
    readonly property color cream: "#e4dcc6"
    readonly property color amber: "#f0a43a"
    readonly property color deck: "#151617"
    // Wow and flutter act only with Motion on (the plug-in reads the tape
    // through a moving delay then); with it off the two knobs are shown dim
    // so nobody turns them and hears nothing.
    readonly property bool motionOn: face.now("motion").step === 1
    readonly property int labelY: 348

    objectName: "faceplate_tape"
    height: 386
    paintTop: "#323436"
    paintBottom: "#222325"
    ink: tape.cream
    finish: "grain"

    // --- parts -------------------------------------------------------------

    // An engraved caption under a control, centred on its x.
    component Caption: Text {
        property real cx: 0
        x: Math.round(cx - width / 2); y: tape.labelY
        color: tape.cream
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1.6 }
    }

    // A group frame: an engraved hairline with its title cut into the top edge.
    component Group: Item {
        property string title: ""
        Rectangle {
            anchors.fill: parent; radius: 5
            color: "transparent"; border.color: "#5a5c5e"; opacity: 0.8
        }
        Rectangle {   // the shadow side of the engraving
            anchors { fill: parent; topMargin: 1; leftMargin: 1 }
            radius: 5; color: "transparent"; border.color: "#0c0c0d"; opacity: 0.5; z: -1
        }
        Rectangle {
            x: Math.round(parent.width / 2 - width / 2); y: -6
            width: titleText.implicitWidth + 14; height: 12
            color: "#2b2c2e"
            Text {
                id: titleText
                anchors.centerIn: parent
                text: parent.parent.title; color: tape.cream; opacity: 0.85
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 2.2 }
            }
        }
    }

    // A straight run of tape between two points.
    component TapeRun: Rectangle {
        property real x1: 0
        property real y1: 0
        property real x2: 0
        property real y2: 0
        x: x1; y: y1 - 1
        width: Math.hypot(x2 - x1, y2 - y1); height: 2
        color: "#4a3422"
        transformOrigin: Item.Left
        rotation: Math.atan2(y2 - y1, x2 - x1) * 180 / Math.PI
    }

    // An open reel: the wound tape behind three wide spokes, the rim and the hub.
    component Reel: Item {
        property real pack: 40
        width: 110; height: 110
        Rectangle {
            anchors.centerIn: parent
            width: parent.pack * 2; height: width; radius: width / 2
            color: "#3a2a1b"; border.color: "#1c140d"
            Rectangle {
                anchors.fill: parent; anchors.margins: 4; radius: width / 2
                color: "transparent"; border.color: "#5c4630"; opacity: 0.6
            }
        }
        Repeater {
            model: 3
            Rectangle {
                required property int index
                x: 55 - width / 2; y: 4
                width: 28; height: 51; radius: 6
                transformOrigin: Item.Bottom
                rotation: index * 120
                border.color: "#6b6e70"
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: "#8d9093" }
                    GradientStop { position: 0.5; color: "#c9cbcd" }
                    GradientStop { position: 1.0; color: "#8d9093" }
                }
            }
        }
        Rectangle {   // the rim
            anchors.fill: parent; radius: width / 2
            color: "transparent"; border.color: "#b3b6b8"; border.width: 5
            Rectangle {
                anchors.fill: parent; radius: width / 2
                color: "transparent"; border.color: "#3e4042"; border.width: 1
            }
        }
        Rectangle {   // the hub
            anchors.centerIn: parent
            width: 34; height: 34; radius: 17
            border.color: "#3e4042"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#e6e7e8" }
                GradientStop { position: 1.0; color: "#8e9194" }
            }
            Rectangle { anchors.centerIn: parent; width: 10; height: 10; radius: 5; color: "#1e1f20" }
        }
    }

    // A lamp that tells a truth of the machine, with its name under it.
    component Lamp: Item {
        property bool lit: false
        property color glow: tape.amber
        property string label: ""
        width: 50; height: 30
        Rectangle {
            x: 25 - 9; y: 0; width: 18; height: 18; radius: 9
            color: "#b9bcbf"; border.color: "#55585b"
            Rectangle {
                anchors.centerIn: parent; width: 12; height: 12; radius: 6
                color: parent.parent.lit ? parent.parent.glow : Qt.darker(parent.parent.glow, 3.2)
                border.color: Qt.darker(parent.parent.glow, 1.6)
                Rectangle {   // the glint on the lens
                    x: 3; y: 2; width: 4; height: 3; radius: 2
                    color: "#ffffff"; opacity: parent.parent.parent.lit ? 0.7 : 0.25
                }
            }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter; y: 22
            text: parent.label; color: tape.cream; opacity: 0.85
            font { family: Theme.fontFamily; pixelSize: 8; weight: Font.DemiBold; letterSpacing: 1.4 }
        }
    }

    // --- the reel deck -----------------------------------------------------

    Rectangle {
        x: 44; y: 16; width: 248; height: 198; radius: 4
        color: tape.deck; border.color: "#0a0a0b"
        Rectangle { x: 1; y: 1; width: parent.width - 2; height: 1; color: "#000000"; opacity: 0.6 }
        Rectangle { x: 1; y: parent.height - 2; width: parent.width - 2; height: 1; color: "#4a4c4e" }
    }
    // The tape path, drawn under the reels: off each pack, round the guides and over the heads.
    TapeRun { x1: 66; y1: 100; x2: 128; y2: 178 }
    TapeRun { x1: 128; y1: 178; x2: 204; y2: 178 }
    TapeRun { x1: 204; y1: 178; x2: 266; y2: 98 }
    Reel { x: 50; y: 28; pack: 47 }      // supply
    Reel { x: 172; y: 28; pack: 31 }     // take-up
    Repeater {
        model: [128, 204]
        Rectangle {
            required property real modelData
            x: modelData - 7; y: 171; width: 14; height: 14; radius: 7
            border.color: "#3e4042"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#e0e1e2" }
                GradientStop { position: 1.0; color: "#8a8d90" }
            }
        }
    }
    // The head block under the tape: erase, record, repro.
    Rectangle {
        x: 134; y: 179; width: 64; height: 26; radius: 3
        color: "#2a2b2d"; border.color: "#0a0a0b"
        Repeater {
            model: ["E", "R", "P"]
            Item {
                required property int index
                required property string modelData
                x: 5 + index * 20; y: 0
                Rectangle { width: 14; height: 8; radius: 2; color: "#b6b9bb"; border.color: "#5b5e60" }
                Text {
                    x: 7 - width / 2; y: 10; text: modelData; color: tape.cream; opacity: 0.8
                    font { family: Theme.fontFamily; pixelSize: 8; weight: Font.Bold }
                }
            }
        }
    }

    // --- the meter bridge --------------------------------------------------

    Rectangle {
        x: 302; y: 16; width: 368; height: 198; radius: 4
        color: "#121314"; border.color: "#0a0a0b"
        Rectangle { x: 1; y: parent.height - 2; width: parent.width - 2; height: 1; color: "#4a4c4e" }
    }
    Repeater {
        model: [
            { name: "faceVuIn", kind: "input", x: 310, caption: "RECORD", under: "RECORD  ·  INPUT" },
            { name: "faceVu", kind: "output", x: 490, caption: "REPRO", under: "REPRO  ·  OUTPUT" }
        ]
        Item {
            required property var modelData
            // The lamps behind the dial: a warm glow round the meter.
            Rectangle {
                x: modelData.x - 4; y: 24; width: 184; height: 108; radius: 6
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#3a2a12" }
                    GradientStop { position: 1.0; color: "#1a140b" }
                }
            }
            FaceVu {
                objectName: modelData.name
                x: modelData.x; y: 30; width: 176; height: 100
                readonly property var level: tape.face.meter(modelData.kind)
                valid: level.valid === true
                value: tape.face.outputVu(level.value, 4)
                caption: modelData.caption
            }
            Text {
                x: modelData.x + 88 - width / 2; y: 146; text: modelData.under; color: tape.cream
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.4 }
            }
        }
    }
    Text {
        x: 486 - width / 2; y: 186; text: "0 VU = +4 dBu"; color: tape.cream; opacity: 0.7
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.2 }
    }
        Lamp { objectName: "faceMotionLamp"; x: 612; y: 172; lit: tape.motionOn; label: "MOTION" }

    // --- name, IN switch, oversampling --------------------------------------

    Text {
        x: 684; y: 16; text: "AS Tape"; color: tape.cream
        font { family: Theme.fontFamily; pixelSize: 24; weight: Font.Black; letterSpacing: 2.4 }
    }
    Text {
        x: 685; y: 48; text: "TWO-TRACK MASTER RECORDER"; color: tape.cream; opacity: 0.9
        font { family: Theme.fontFamily; pixelSize: 8; weight: Font.DemiBold; letterSpacing: 1.0 }
    }
    Rectangle { x: 685; y: 64; width: 171; height: 1; color: tape.amber; opacity: 0.7 }
    Text {
        x: 685; y: 70; text: "SONORA ENGINEERING"; color: tape.cream; opacity: 0.6
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.6 }
    }
    Lamp { objectName: "faceLamp"; x: 685; y: 90; lit: !tape.bypassed; glow: "#e8402f"; label: "" }
    FaceToggle {
        objectName: "facePower"
        face: tape.face
        mini: true
        x: 712 - width / 2; y: 110
        up: !tape.bypassed
        upLabel: "IN"; downLabel: "OUT"; ink: tape.cream; labelPx: 9
        hint: tape.bypassed ? "Out of circuit (bypassed). Click to put it in" : "In circuit. Click to bypass"
        onFlipped: tape.bypassClicked()
    }
    FaceSelector {
        face: tape.face; param: "quality"
        size: 34; x: 816 - size / 2; y: 190 - size / 2
        marks: ["ECO", "STD", "HIGH", "OFF"]; spread: 110; ink: tape.cream; markPx: 8
    }
    Text {
        x: 816 - width / 2; y: 214; text: "OVERSAMPLING"; color: tape.cream
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.2 }
    }

    // Voicing: Classic is the earlier model, kept for sessions already mixed
    // (ADR-0369); Open is the default of a new instance.
    FaceSelector {
        face: tape.face; param: "voicing"
        size: 30; x: 766 - size / 2; y: 130 - size / 2
        marks: ["CLASSIC", "OPEN"]; spread: 45; ink: tape.cream; markPx: 8
    }
    Text {
        x: 766 - width / 2; y: 156; text: "VOICING"; color: tape.cream
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.2 }
    }

    // --- the control row -----------------------------------------------------

    Group { x: 44; y: 234; width: 218; height: 140; title: "LEVELS" }
    Group { x: 274; y: 234; width: 196; height: 140; title: "HEADS" }
    Group { x: 482; y: 234; width: 374; height: 140; title: "TAPE MOTION" }

    Repeater {
        model: [
            { key: "drive", label: "RECORD dB", x: 100, size: 56, marks: ["-12", "0", "+12", "+24"] },
            { key: "output", label: "REPRO dB", x: 206, size: 56, marks: ["-24", "-12", "0", "+12"] },
            { key: "bump", label: "HEAD BUMP %", x: 328, size: 56, marks: ["0", "25", "50", "75", "100"] }
        ]
        Item {
            required property var modelData
            FaceKnob {
                face: tape.face; param: modelData.key
                x: modelData.x - size / 2; y: 300 - size / 2
                look: "knurled"; size: modelData.size
                marks: modelData.marks
                markPx: 9; markRadius: 42; ink: tape.cream
            }
            Caption { cx: modelData.x; text: modelData.label }
        }
    }
    FaceSelector {
        face: tape.face; param: "eq"
        size: 40; x: 422 - size / 2; y: 300 - size / 2
        marks: ["NAB", "IEC"]; spread: 45; ink: tape.cream; markPx: 9
    }
    Caption { cx: 422; text: "EQ CURVE" }

    FaceSelector {
        face: tape.face; param: "speed"
        size: 40; x: 536 - size / 2; y: 300 - size / 2
        marks: ["7.5", "15", "30"]; spread: 55; ink: tape.cream; markPx: 9
    }
    Caption { cx: 536; text: "SPEED IPS" }
    FaceToggle {
        face: tape.face; param: "motion"
        x: 616 - width / 2; y: 256
        upLabel: "ON"; downLabel: "OFF"; ink: tape.cream; labelPx: 8
    }
    Caption { cx: 616; text: "MOTION" }
    Repeater {
        model: [
            { key: "wow", label: "WOW %", x: 702, marks: ["0", ".1", ".2", ".3"] },
            { key: "flutter", label: "FLUTTER %", x: 796, marks: ["0", ".1", ".2"] }
        ]
        Item {
            required property var modelData
            FaceKnob {
                face: tape.face; param: modelData.key
                x: modelData.x - size / 2; y: 300 - size / 2
                look: "knurled"; size: 48
                marks: modelData.marks
                markPx: 9; markRadius: 38; ink: tape.cream
                opacity: tape.motionOn ? 1.0 : 0.35
            }
            Caption { cx: modelData.x; text: modelData.label; opacity: tape.motionOn ? 1.0 : 0.35 }
        }
    }
}
