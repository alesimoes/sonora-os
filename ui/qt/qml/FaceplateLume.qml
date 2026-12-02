// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS-2R: the faceplate of our optical levelling amplifier, the reissue
// (plugins/native/opto; AS-2A is the owner's circuit, FaceplateAs2a.qml): a brushed silver 3U panel with rack ears, one large
// backlit VU in the centre, a knurled GAIN knob on its left and a PEAK
// REDUCTION knob on its right, the mode and link toggles at the left edge,
// the side-chain and mix trimmers under the meter, and the meter selector,
// the POWER switch and the red pilot lamp at the right edge. Our own name and lettering; nothing here is a
// brand's. The controls are the panel's parameters (FaceBridge); the meter
// selector is a view of the meter, not a parameter (gain reduction, or the
// output level against +10 or +4 dBu), and POWER is the insert's bypass.
import QtQuick
import Sonora

FacePanel {
    id: lume
    required property FaceBridge face
    // The insert's bypass, and the click on POWER.
    property bool bypassed: false
    signal bypassClicked()
    // Every parameter this panel carries: the generic panel lists the rest.
    readonly property var covered: ["peak_reduction", "gain", "mode", "link", "external_sc", "emphasis", "mix",
                                    "quality"]
    // What the needle reads: 0 gain reduction, 1 output against +10 dBu, 2 against +4.
    property int meterView: 0
    readonly property int meterRef: meterView === 1 ? 10 : 4
    readonly property color accent: "#8f1f24"

    objectName: "faceplate_lume"
    paintTop: "#d6d9db"
    paintBottom: "#b7bcbf"
    ink: "#25272a"
    finish: "brushed"
    screws: [[48, 16], [852, 16], [48, 233], [852, 233], [450, 10], [450, 239]]

    // Small engraved caption under a control.
    component Caption: Text {
        property real cx: 0
        x: cx - width / 2
        color: lume.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.DemiBold; letterSpacing: 1.4 }
    }
    // An engraved box round a group of controls, with its name on the top edge.
    component Group: Item {
        property string title: ""
        Rectangle {
            anchors.fill: parent; radius: 3
            color: "transparent"; border.color: "#6625272a"; border.width: 1
        }
        Rectangle {
            x: 10; y: -6; width: gtitle.implicitWidth + 10; height: 12
            color: lume.paintTop
        }
        Text {
            id: gtitle
            x: 15; y: -6
            text: parent.title; color: lume.ink
            font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 1.6 }
        }
    }

    // The wordmark: ours, plain, one straight rule.
    Text {
        x: 62; y: 26
        text: "AS-2R"
        color: lume.accent
        font { family: Theme.fontFamily; pixelSize: 32; weight: Font.Bold; letterSpacing: 1.5 }
    }
    Rectangle { x: 64; y: 66; width: 150; height: 1.5; color: lume.accent }
    Text {
        x: 64; y: 72
        text: "OPTICAL LEVELING AMPLIFIER"
        color: lume.accent
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.DemiBold; letterSpacing: 1.2 }
    }
    Text {
        x: 64; y: 86
        text: "SONORA ENGINEERING"
        color: lume.ink; opacity: 0.75
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.8 }
    }

    // Left edge: how it works, and how the two channels are tied.
    FaceToggle {
        face: lume.face; param: "mode"
        x: 80 - width / 2; y: 112
        upLabel: "LIMIT"; downLabel: "COMPRESS"; ink: lume.ink; labelPx: 10
    }
    FaceToggle {
        face: lume.face; param: "link"
        x: 158 - width / 2; y: 112
        upLabel: "STEREO"; downLabel: "DUAL"; ink: lume.ink; labelPx: 10
    }

    // GAIN: the make-up gain in dB, printed as it is (-12 to +40).
    FaceKnob {
        face: lume.face; param: "gain"
        x: 272 - size / 2; y: 118 - size / 2
        look: "knurled"; size: 68
        marks: ["-12", "-8", "-4", "0", "4", "8", "12", "16", "20", "24", "28", "32", "36", "40"]
        markPx: 8; radialMarks: true; markRadius: 51; ink: lume.ink
    }
    Caption { cx: 272; y: 190; text: "GAIN (dB)" }

    FaceVu {
        id: meter
        objectName: "faceVu"
        x: 335; y: 20; width: 230; height: 124
        wordmark: "AS-2R"
        readonly property var gr: lume.face.meter("gain_reduction")
        readonly property var out: lume.face.meter("output")
        valid: lume.meterView === 0 ? gr.valid === true : out.valid === true
        // Output: 0 VU at +10 or +4 dBu, 0 dBu being -18 dBFS, which the dial says.
        value: lume.meterView === 0 ? -gr.value : lume.face.outputVu(out.value, lume.meterRef)
        caption: lume.meterView === 0 ? "GAIN REDUCTION"
                                      : "OUT +" + lume.meterRef + " (0 dBu = -18 dBFS)"
    }
    // The warm light behind the dial.
    Rectangle {
        x: 335; y: 20; width: 230; height: 124
        color: "#ffb347"; opacity: 0.10
        enabled: false
    }

    // Under the meter: the side-chain and the blend.
    Group {
        title: "SIDE-CHAIN"
        x: 345; y: 160; width: 150; height: 76
        FaceToggle {
            face: lume.face; param: "external_sc"; mini: true
            x: 38 - width / 2; y: 4
            upLabel: "EXT KEY"; ink: lume.ink; labelPx: 9
        }
        FaceKnob {
            face: lume.face; param: "emphasis"
            x: 108 - size / 2; y: 30 - size / 2
            look: "mini"; size: 24; ticks: false
        }
        Caption { cx: 108; y: 48; text: "HF EMPH"; font.pixelSize: 9 }
    }
    FaceKnob {
        face: lume.face; param: "mix"
        x: 535 - size / 2; y: 196 - size / 2
        look: "mini"; size: 24; ticks: false
    }
    Caption { cx: 535; y: 214; text: "MIX"; font.pixelSize: 9 }

    // PEAK REDUCTION: how hard it works, 0 to 100.
    FaceKnob {
        face: lume.face; param: "peak_reduction"
        x: 628 - size / 2; y: 118 - size / 2
        look: "knurled"; size: 68
        marks: ["0", "10", "20", "30", "40", "50", "60", "70", "80", "90", "100"]
        radialMarks: true; markRadius: 51; ink: lume.ink
    }
    Caption { cx: 628; y: 190; text: "PEAK REDUCTION" }

    // Right edge: what the meter reads, POWER and the pilot lamp.
    FaceMeterSelect {
        face: lume.face
        x: 794 - 26; y: 52 - 26
        labels: ["OUTPUT +10", "GAIN REDUCTION", "OUTPUT +4"]
        // Printed left to right; the meter's views are 0 GR, 1 +10, 2 +4.
        current: lume.meterView === 0 ? 1 : lume.meterView === 1 ? 0 : 2
        ink: lume.ink
        onPicked: (index) => lume.meterView = index === 1 ? 0 : index === 0 ? 1 : 2
    }
    Caption { cx: 794; y: 92; text: "METER" }
    FaceToggle {
        objectName: "facePower"
        face: lume.face
        x: 770 - width / 2; y: 124
        up: !lume.bypassed
        upLabel: "ON"; downLabel: "POWER"; ink: lume.ink; labelPx: 10
        hint: lume.bypassed ? "Bypassed. Click to process" : "Processing. Click to bypass"
        onFlipped: lume.bypassClicked()
    }
    Rectangle {
        objectName: "faceLamp"
        x: 828; y: 150; width: 16; height: 16; radius: 8
        color: "#c8cbce"; border.color: "#6b6e72"
        Rectangle {
            anchors.centerIn: parent
            width: 11; height: 11; radius: 5.5
            color: lume.bypassed ? "#5a1512" : "#ee3b2c"
            border.color: lume.bypassed ? "#3a0d0b" : "#ff9a8a"
        }
    }
    Caption { cx: 836; y: 172; text: "PILOT"; font.pixelSize: 8 }
}
