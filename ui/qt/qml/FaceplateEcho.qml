// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Echo: the faceplate of our delay (plugins/native/delay), drawn as a
// head-based tape echo: two reels, the tape over its guides and the head
// block above, then the controls in two engraved groups. DELAY TIME holds the
// time of each side (a knob, or a note value when SYNC is on), LINK (the
// right side follows the left) and SYNC; REPEATS AND TONE holds the repeats,
// the echo volume (the mix), the two filters in the repeat loop and, up on
// the deck, PING-PONG and the tempo used when the host gives none. Under the
// name, CHARACTER picks what a repeat goes through, and WEAR, drawn only on
// TAPE, how worn that tape is. The
// controls that do nothing in the present setting are shown dim (the times
// when SYNC is on, the notes and the tempo when it is off, the right side
// when it is linked). Every control is a parameter of the delay; the reels
// are still, as the tape machine's: a turning picture would redraw all the
// time for nothing the audio does, and there are no transport buttons.
import QtQuick
import Sonora

FacePanel {
    id: echo
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: ["sync", "time_l", "note_l", "link", "time_r", "note_r", "tempo", "feedback",
                                    "pingpong", "hpf", "lpf", "mix", "character", "wear", "quality"]
    readonly property bool synced: face.now("sync").step === 1
    readonly property bool linked: face.now("link").step === 1
    readonly property bool taped: face.now("character").step === 2
    readonly property real dim: 0.35
    readonly property color paper: "#859683"

    objectName: "faceplate_echo"
    height: 330
    paintTop: "#90a18d"
    paintBottom: "#788977"
    ink: "#1f2420"
    finish: "grain"
    screws: [[48, 14], [852, 14], [48, 316], [852, 316]]

    component Caption: Text {
        property real cx: 0
        property real fade: 1
        x: cx - width / 2
        opacity: fade
        color: echo.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.DemiBold; letterSpacing: 0.8 }
    }
    component Group: Item {
        property string title: ""
        Rectangle {
            anchors.fill: parent; radius: 3
            color: "transparent"; border.color: "#661f2420"; border.width: 1
        }
        Rectangle { x: 12; y: -6; width: gtitle.implicitWidth + 10; height: 12; color: echo.paper }
        Text {
            id: gtitle
            x: 17; y: -6
            text: parent.title; color: echo.ink
            font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 1.8 }
        }
    }
    // A reel: the flange with its cut-outs, the tape pack, the hub.
    component Reel: Item {
        property real pack: 40
        width: 120; height: 120
        Rectangle {
            anchors.fill: parent; radius: width / 2
            border.color: "#202220"; border.width: 1.5
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#dadcda" }
                GradientStop { position: 1.0; color: "#8f928f" }
            }
        }
        Rectangle {
            anchors.centerIn: parent
            width: parent.pack * 2; height: width; radius: width / 2
            color: "#33261a"; border.color: "#1c140d"
            Rectangle {
                anchors.fill: parent; anchors.margins: 3; radius: width / 2
                color: "transparent"; border.color: "#5a4631"; opacity: 0.5
            }
        }
        Repeater {
            model: 3
            Rectangle {
                required property int index
                readonly property real rad: (index * 120 - 90) * Math.PI / 180
                x: 60 + 42 * Math.cos(rad) - 9; y: 60 + 42 * Math.sin(rad) - 9
                width: 18; height: 18; radius: 9
                color: echo.paintBottom; border.color: "#202220"
                visible: parent.pack < 38
            }
        }
        Rectangle {
            anchors.centerIn: parent
            width: 32; height: 32; radius: 16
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
                    width: 3; height: 24; color: "#5b5e5b"
                    rotation: index * 60
                }
            }
            Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 4.5; color: "#2c2e2c" }
        }
    }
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

    // The name plate.
    Text {
        id: echoName
        x: 46; y: 20; text: "AS Echo"; color: echo.ink
        font { family: Theme.fontFamily; pixelSize: 30; weight: Font.Black; letterSpacing: 1.5 }
    }
    Rectangle { x: 48; y: 60; width: echoName.implicitWidth; height: 1.5; color: echo.ink }
    Text {
        x: 48; y: 67; text: "TAPE ECHO"; color: echo.ink
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.DemiBold; letterSpacing: 2.4 }
    }
    Text {
        x: 48; y: 84; text: "SONORA ENGINEERING"; color: echo.ink; opacity: 0.75
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.8 }
    }

    // What each repeat goes through.
    FaceSelector {
        face: echo.face; param: "character"
        size: 30; x: 98 - size / 2; y: 134 - size / 2
        marks: ["DIGITAL", "CLEAN", "TAPE"]; spread: 70; markPx: 8; ink: echo.ink
    }
    Caption { cx: 98; y: 152; text: "CHARACTER"; font.pixelSize: 9 }
    FaceKnob {
        visible: echo.taped
        face: echo.face; param: "wear"
        x: 208 - size / 2; y: 122 - size / 2
        look: "knurled"; size: 34
        marks: ["0", "50", "100"]; markPx: 8; markRadius: 28; ink: echo.ink
    }
    Caption { visible: echo.taped; cx: 208; y: 152; text: "WEAR"; font.pixelSize: 9 }

    // The deck: record side reel, play side reel, the tape and the heads.
    Reel { x: 270; y: 14; pack: 42 }
    Reel { x: 510; y: 14; pack: 30 }
    TapeRun { x1: 366; y1: 102; x2: 414; y2: 120 }
    TapeRun { x1: 414; y1: 120; x2: 486; y2: 120 }
    TapeRun { x1: 486; y1: 120; x2: 534; y2: 100 }
    Repeater {
        model: [414, 486]
        Rectangle {
            required property real modelData
            x: modelData - 8; y: 112; width: 16; height: 16; radius: 8
            border.color: "#202220"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#cfd1cf" }
                GradientStop { position: 1.0; color: "#8a8d8a" }
            }
        }
    }
    Rectangle {
        x: 430; y: 92; width: 40; height: 26; radius: 3
        color: "#1f211e"; border.color: "#0f100e"
        Repeater {
            model: 3
            Rectangle {
                required property int index
                x: 4 + index * 12; y: 14; width: 10; height: 12; radius: 2
                color: "#a9aca8"; border.color: "#5b5e5b"
            }
        }
    }
    Text {
        x: 450 - width / 2; y: 134; text: "ERASE   RECORD   PLAY"; color: echo.ink; opacity: 0.8
        font { family: Theme.fontFamily; pixelSize: 7; letterSpacing: 1.2 }
    }

    // On the deck, right: the ping-pong and the tempo used with no host tempo.
    FaceToggle {
        face: echo.face; param: "pingpong"
        x: 740 - width / 2; y: 20
        downLabel: "PING-PONG"; ink: echo.ink; labelPx: 9
    }
    FaceKnob {
        face: echo.face; param: "tempo"
        x: 674 - size / 2; y: 60 - size / 2
        look: "knurled"; size: 34
        marks: ["20", "160", "300"]; markPx: 8; markRadius: 28; ink: echo.ink
        opacity: echo.synced ? 1 : echo.dim
    }
    Caption { cx: 674; y: 94; text: "TEMPO"; font.pixelSize: 9; fade: echo.synced ? 1 : echo.dim }

    // The pilot lamp and the IN switch.
    Rectangle {
        objectName: "faceLamp"
        x: 800; y: 24; width: 14; height: 14; radius: 7
        color: "#c8cbce"; border.color: "#6b6e72"
        Rectangle {
            anchors.centerIn: parent
            width: 9; height: 9; radius: 4.5
            color: echo.bypassed ? "#5a1512" : "#e8402f"
            border.color: echo.bypassed ? "#3a0d0b" : "#ff8a7a"
        }
    }
    FaceToggle {
        objectName: "facePower"
        face: echo.face
        x: 850 - width / 2; y: 22
        up: !echo.bypassed
        upLabel: "IN"; ink: echo.ink; labelPx: 10
        hint: echo.bypassed ? "Out of circuit (bypassed). Click to put it in" : "In circuit. Click to bypass"
        onFlipped: echo.bypassClicked()
    }

    // DELAY TIME: SYNC, then the left side, LINK, then the right side.
    Group { title: "DELAY TIME"; x: 36; y: 172; width: 474; height: 146 }
    FaceToggle {
        face: echo.face; param: "sync"
        x: 70 - width / 2; y: 222
        downLabel: "SYNC"; ink: echo.ink; labelPx: 10
    }
    Repeater {
        model: [
            { time: "time_l", note: "note_l", side: "LEFT", tx: 150, nx: 240, right: false },
            { time: "time_r", note: "note_r", side: "RIGHT", tx: 376, nx: 466, right: true }
        ]
        Item {
            id: side
            required property var modelData
            readonly property bool free: !modelData.right || !echo.linked
            FaceKnob {
                face: echo.face; param: side.modelData.time
                x: side.modelData.tx - size / 2; y: 242 - size / 2
                look: "knurled"; size: 52
                marks: ["1", "4", "16", "63", "250", "1k", "4k"]
                markPx: 8; markRadius: 42; ink: echo.ink
                opacity: !echo.synced && side.free ? 1 : echo.dim
            }
            Caption {
                cx: side.modelData.tx; y: 296; text: "TIME " + side.modelData.side + " (ms)"
                fade: !echo.synced && side.free ? 1 : echo.dim
            }
            FaceSelector {
                face: echo.face; param: side.modelData.note
                size: 40; x: side.modelData.nx - size / 2; y: 248 - size / 2
                marks: ["1/64", "1/32T", "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D",
                        "1/4", "1/2T", "1/4D", "1/2", "1/1T", "1/2D", "1/1"]
                spread: 150; radial: true; markPx: 8; ink: echo.ink
                opacity: echo.synced && side.free ? 1 : echo.dim
            }
            Caption {
                cx: side.modelData.nx; y: 296; text: "NOTE " + side.modelData.side
                fade: echo.synced && side.free ? 1 : echo.dim
            }
        }
    }
    FaceToggle {
        face: echo.face; param: "link"
        x: 306 - width / 2; y: 216
        downLabel: "LINK\nR = L"; ink: echo.ink; labelPx: 10
    }

    // REPEATS AND TONE: the repeats, the echo volume and the loop's filters.
    Group { title: "REPEATS AND TONE"; x: 534; y: 172; width: 328; height: 146 }
    Repeater {
        model: [
            { key: "feedback", label: "REPEATS", x: 590, marks: ["0", "24", "48", "71", "95"] },
            { key: "mix", label: "ECHO VOLUME", x: 686, marks: ["0", "25", "50", "75", "100"] }
        ]
        Item {
            required property var modelData
            FaceKnob {
                face: echo.face; param: modelData.key
                x: modelData.x - size / 2; y: 242 - size / 2
                look: "knurled"; size: 56
                marks: modelData.marks; markPx: 9; markRadius: 44; ink: echo.ink
            }
            Caption { cx: modelData.x; y: 296; text: modelData.label }
        }
    }
    Repeater {
        model: [
            { key: "hpf", label: "LOW CUT", x: 770, marks: ["20", "200", "2k"] },
            { key: "lpf", label: "HIGH CUT", x: 828, marks: ["1k", "4.5k", "20k"] }
        ]
        Item {
            required property var modelData
            FaceKnob {
                face: echo.face; param: modelData.key
                x: modelData.x - size / 2; y: 242 - size / 2
                look: "knurled"; size: 34
                marks: modelData.marks; markPx: 8; markRadius: 28; ink: echo.ink
            }
            Caption { cx: modelData.x; y: 296; text: modelData.label; font.pixelSize: 9 }
        }
    }
}
