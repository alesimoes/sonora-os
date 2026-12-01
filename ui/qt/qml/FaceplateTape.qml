// SPDX-License-Identifier: GPL-3.0-or-later
//
// SN-Fita: the faceplate of our tape machine (plugins/native/tape), drawn as
// the machine and not as a rack panel: two reels with their tape, the tape
// path over two guides and the three heads, a level meter above them, the
// record, repro and head-bump knobs under the left reel and the motion
// controls under the right one. The pictures are ours, drawn from scratch;
// no transport buttons: the plug-in has none and a button that moves nothing
// would lie. The reels are still (a turning picture would redraw all the
// time, for nothing the audio does).
import QtQuick
import Sonora

FacePanel {
    id: tape
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: ["drive", "output", "bump", "wow", "flutter", "motion", "speed", "eq", "quality"]
    readonly property color cream: "#ece6d2"
    // Wow and flutter act only with Motion on (the plug-in reads the tape
    // through a moving delay then); with it off the two knobs are shown dim
    // so nobody turns them and hears nothing.
    readonly property bool motionOn: face.now("motion").step === 1

    objectName: "faceplate_tape"
    height: 330
    paintTop: "#565b4f"
    paintBottom: "#3f443a"
    ink: tape.cream
    finish: "brushed"
    screws: [[43, 14], [43, 316], [857, 14], [857, 316]]

    // A straight run of tape between two points.
    component TapeRun: Rectangle {
        property real x1: 0
        property real y1: 0
        property real x2: 0
        property real y2: 0
        x: x1; y: y1 - 1
        width: Math.hypot(x2 - x1, y2 - y1); height: 2.5
        color: "#3a2a1c"
        transformOrigin: Item.Left
        rotation: Math.atan2(y2 - y1, x2 - x1) * 180 / Math.PI
    }

    // A reel: the flange with its three cut-outs, the tape pack, the hub.
    component Reel: Item {
        property real pack: 60
        width: 176; height: 176
        Rectangle {
            anchors.fill: parent; radius: width / 2
            border.color: "#202220"; border.width: 1.5
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#d4d6d4" }
                GradientStop { position: 1.0; color: "#8f928f" }
            }
        }
        Rectangle {
            anchors.centerIn: parent
            width: parent.pack * 2; height: width; radius: width / 2
            color: "#33261a"; border.color: "#1c140d"
            Rectangle {   // a glint on the wound tape
                anchors.fill: parent; anchors.margins: 3; radius: width / 2
                color: "transparent"; border.color: "#5a4631"; opacity: 0.5
            }
        }
        Repeater {
            model: 3
            Rectangle {
                required property int index
                readonly property real rad: (index * 120 - 90) * Math.PI / 180
                x: 88 + 60 * Math.cos(rad) - 13; y: 88 + 60 * Math.sin(rad) - 13
                width: 26; height: 26; radius: 13
                color: tape.paintBottom; border.color: "#202220"
                visible: parent.pack < 52
            }
        }
        Rectangle {   // hub
            anchors.centerIn: parent
            width: 44; height: 44; radius: 22
            border.color: "#202220"; border.width: 1.5
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#e3e5e3" }
                GradientStop { position: 1.0; color: "#9a9d9a" }
            }
            Repeater {
                model: 3
                Rectangle {
                    required property int index
                    anchors.centerIn: parent
                    width: 4; height: 32; color: "#5b5e5b"
                    rotation: index * 60
                }
            }
            Rectangle { anchors.centerIn: parent; width: 12; height: 12; radius: 6; color: "#2c2e2c" }
        }
    }

    // The name plate and the lamp.
    Text {
        x: 44; y: 20; text: "AS-TAPE"; color: tape.cream
        font { family: Theme.fontFamily; pixelSize: 17; weight: Font.Black; letterSpacing: 1.6 }
    }
    Text {
        x: 44; y: 42; text: "TAPE MACHINE"; color: tape.cream
        font { family: Theme.fontFamily; pixelSize: 11; letterSpacing: 2.4 }
    }
    Text {
        x: 44; y: 58; text: "SONORA ENGINEERING"; color: tape.cream; opacity: 0.8
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.8 }
    }

    Reel { x: 174; y: 20; pack: 70 }                 // supply
    Reel { x: 560; y: 20; pack: 42 }                 // take-up

    // The tape path: off the supply reel's lower edge, round the guides and past the heads.
    TapeRun { x1: 250; y1: 196; x2: 378; y2: 252 }
    TapeRun { x1: 378; y1: 252; x2: 522; y2: 252 }
    TapeRun { x1: 522; y1: 252; x2: 660; y2: 196 }
    Repeater {
        model: [378, 522]
        Rectangle {
            required property real modelData
            x: modelData - 9; y: 243; width: 18; height: 18; radius: 9
            border.color: "#202220"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#cfd1cf" }
                GradientStop { position: 1.0; color: "#8a8d8a" }
            }
        }
    }
    // The head block: erase, record, repro.
    Rectangle {
        x: 412; y: 226; width: 76; height: 26; radius: 3
        color: "#1f211e"; border.color: "#0f100e"
        Repeater {
            model: ["ERASE", "REC", "REPRO"]
            Item {
                required property int index
                required property string modelData
                x: 6 + index * 22; y: 2
                Rectangle { width: 18; height: 11; radius: 2; color: "#a9aca8"; border.color: "#5b5e5b" }
                Text {
                    y: 12; x: 9 - width / 2; text: modelData; color: tape.cream
                    font { family: Theme.fontFamily; pixelSize: 6; letterSpacing: 0.4 }
                }
            }
        }
    }
    Text {
        x: 450 - width / 2; y: 270; text: "HEADS"; color: tape.cream; opacity: 0.8
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 2 }
    }

    FaceVu {
        objectName: "faceVu"
        x: 360; y: 24; width: 180; height: 96
        readonly property var out: tape.face.meter("output")
        valid: out.valid === true
        value: tape.face.outputVu(out.value, 4)
        caption: "OUTPUT"
    }

    // The pilot lamp and the IN switch.
    Rectangle {
        objectName: "faceLamp"
        x: 800; y: 24; width: 14; height: 14; radius: 7
        color: "#c8cbce"; border.color: "#6b6e72"
        Rectangle {
            anchors.centerIn: parent
            width: 9; height: 9; radius: 4.5
            color: tape.bypassed ? "#5a1512" : "#e8402f"
            border.color: tape.bypassed ? "#3a0d0b" : "#ff8a7a"
        }
    }
    FaceToggle {
        objectName: "facePower"
        face: tape.face
        x: 850 - width / 2; y: 22
        up: !tape.bypassed
        upLabel: "IN"; ink: tape.cream; labelPx: 10
        hint: tape.bypassed ? "Out of circuit (bypassed). Click to put it in" : "In circuit. Click to bypass"
        onFlipped: tape.bypassClicked()
    }

    // Under the supply reel: record level, repro level and the head bump.
    Repeater {
        model: [
            { key: "drive", label: "RECORD", x: 96, marks: ["-12", "0", "+12", "+24"] },
            { key: "output", label: "REPRO", x: 200, marks: ["-24", "-12", "0", "+12"] },
            { key: "bump", label: "HEAD BUMP", x: 304, marks: ["0", "25", "50", "75", "100"] }
        ]
        Item {
            required property var modelData
            FaceKnob {
                face: tape.face; param: modelData.key
                x: modelData.x - size / 2; y: 258 - size / 2
                look: "knurled"; size: 50
                marks: modelData.marks
                markPx: 9; markRadius: 40; ink: tape.cream
            }
            Text {
                x: modelData.x - width / 2; y: 296; text: modelData.label; color: tape.cream
                font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1.6 }
            }
        }
    }

    // Under the take-up reel: the motion of the tape and its speed.
    Repeater {
        model: [{ key: "wow", label: "WOW", x: 596 }, { key: "flutter", label: "FLUTTER", x: 668 }]
        Item {
            required property var modelData
            FaceKnob {
                face: tape.face; param: modelData.key
                x: modelData.x - size / 2; y: 252 - size / 2
                look: "knurled"; size: 32; ticks: false
                opacity: tape.motionOn ? 1.0 : 0.35
            }
            Text {
                x: modelData.x - width / 2; y: 296; text: modelData.label; color: tape.cream
                opacity: tape.motionOn ? 1.0 : 0.35
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 1.2 }
            }
        }
    }
    FaceToggle {
        face: tape.face; param: "motion"
        x: 730 - width / 2; y: 240
        downLabel: "MOTION"; ink: tape.cream; labelPx: 9
    }
    FaceSelector {
        face: tape.face; param: "speed"
        size: 34; x: 790 - size / 2; y: 244 - size / 2
        marks: ["7.5", "15", "30"]; spread: 55; ink: tape.cream; markPx: 9
    }
    Text {
        x: 790 - width / 2; y: 296; text: "IPS"; color: tape.cream
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 1.2 }
    }
    FaceSelector {
        face: tape.face; param: "eq"
        size: 34; x: 850 - size / 2; y: 244 - size / 2
        marks: ["NAB", "IEC"]; spread: 45; ink: tape.cream; markPx: 9
    }
    Text {
        x: 850 - width / 2; y: 296; text: "EQ"; color: tape.cream
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 1.2 }
    }
}
