// SPDX-License-Identifier: GPL-3.0-or-later
//
// SN-Talon: the faceplate of our FET peak limiter (plugins/native/fet),
// drawn from docs/images/plugins/mockups/sn-talon: a 2U panel, brushed
// aluminium on the left with the knurled level knobs and the small timing
// knobs, a painted blue section on the right with the meter in a recess, and
// two columns of black push buttons. Our own name and lettering; nothing
// here is a brand's.
//
// ATTACK and RELEASE are printed 1 to 7 and turn against their parameters (7
// is the fastest, the least time), as on such a unit. Shift-click on a ratio
// button is "all buttons" (every block in). The METER column is a view of
// the meter, not a parameter: gain reduction, the output against +8 or +4
// dBu, or off. BYPASS is the insert's.
import QtQuick
import Sonora

FacePanel {
    id: talon
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: ["input", "output", "attack", "release", "ratio", "link", "external_sc", "mix",
                                    "quality"]
    // What the needle reads: 0 gain reduction, 1 output against +8 dBu, 2 against +4, 3 off.
    property int meterView: 0
    readonly property int meterRef: meterView === 1 ? 8 : 4
    readonly property color white: "#f3f6fa"

    objectName: "faceplate_talon"
    height: 166
    paintTop: "#d7d9db"
    paintBottom: "#bfc1c4"
    ink: "#26282a"
    finish: "brushed"
    screws: [[43, 14], [43, 152], [476, 14], [476, 152]]

    // What a knob stands at, with its unit: the 1 to 7 of the timing scales does not say
    // how many ms, nor the level scales how many dB between two marks.
    component Value: Text {
        required property string param
        objectName: "faceValue_" + param
        text: talon.face.now(param).text
        color: talon.ink
        font { family: Theme.fontFamily; pixelSize: 9; features: { "tnum": 1 } }
    }

    // The engraved outlines of the two sections on the silver.
    Rectangle { x: 56; y: 8; width: 262; height: 150; radius: 3; color: "transparent"; border.color: "#8d9093" }
    Rectangle { x: 326; y: 8; width: 142; height: 150; radius: 3; color: "transparent"; border.color: "#8d9093" }
    Text {
        x: 66; y: 13
        text: "AS-1176"; color: talon.ink
        font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.6 }
    }
    Text {
        x: 150; y: 13
        text: "PEAK LIMITER"; color: talon.ink
        font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 2.4 }
    }

    FaceKnob {
        face: talon.face; param: "input"
        x: 112 - size / 2; y: 88 - size / 2
        look: "knurled"; size: 50
        marks: ["-24", "-12", "0", "+12", "+24"]
        markPx: 9; markRadius: 44; ink: talon.ink
    }
    Text {
        x: 112 - width / 2; y: 141
        text: "INPUT"; color: talon.ink
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold; letterSpacing: 2.2 }
    }
    Value { param: "input"; x: 112 - width / 2; y: 128 }
    // The single pilot hole between the two.
    Rectangle { x: 180; y: 84; width: 4; height: 4; radius: 2; color: "#3a3d40" }
    FaceKnob {
        face: talon.face; param: "output"
        x: 252 - size / 2; y: 88 - size / 2
        look: "knurled"; size: 50
        marks: ["-24", "-12", "0", "+12", "+24"]
        markPx: 9; markRadius: 44; ink: talon.ink
    }
    Text {
        x: 252 - width / 2; y: 141
        text: "OUTPUT"; color: talon.ink
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold; letterSpacing: 2.2 }
    }

    Value { param: "output"; x: 252 - width / 2; y: 128 }

    Text {
        x: 372 - width / 2; y: 9
        text: "ATTACK"; color: talon.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1.6 }
    }
    FaceKnob {
        face: talon.face; param: "attack"; invert: true
        x: 372 - size / 2; y: 50 - size / 2
        look: "knurled"; size: 28
        marks: ["1", "2", "3", "4", "5", "6", "7"]
        markPx: 9; markRadius: 25; ink: talon.ink
    }
    Value { param: "attack"; x: 372 - width / 2; y: 72 }
    Text {
        x: 372 - width / 2; y: 83
        text: "RELEASE"; color: talon.ink
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1.6 }
    }
    FaceKnob {
        face: talon.face; param: "release"; invert: true
        x: 372 - size / 2; y: 122 - size / 2
        look: "knurled"; size: 28
        marks: ["1", "2", "3", "4", "5", "6", "7"]
        markPx: 9; markRadius: 25; ink: talon.ink
    }

    Value { param: "release"; x: 372 - width / 2; y: 145 }

    Text {
        x: 464 - width; y: 13
        text: "RATIO"; color: talon.ink
        font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.6 }
    }
    FaceButtons {
        name: "ratio"
        x: 403; y: 28
        labels: ["20", "12", "8", "4"]
        steps: [3, 2, 1, 0]
        ink: talon.ink
        readonly property int step: talon.face.now("ratio").step
        pressed: (value) => step === 4 || step === value
        onPicked: (value, modifiers) => {
            if (modifiers & Qt.AltModifier) talon.face.reset("ratio")
            else talon.face.pick("ratio", (modifiers & Qt.ShiftModifier) ? 4 : value)
        }
    }

    // The painted blue section.
    Rectangle {
        x: 481; y: 1; width: 393; height: talon.height - 2
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#3576b7" }
            GradientStop { position: 1.0; color: "#2862a0" }
        }
        Rectangle { width: 1; height: parent.height; color: "#1d4a7c" }
    }
    // The pilot lamp: lit while the unit processes.
    Rectangle {
        objectName: "faceLamp"
        x: 513; y: 10; width: 14; height: 14; radius: 7
        color: "#c8cbce"; border.color: "#6b6e72"
        Rectangle {
            anchors.centerIn: parent
            width: 9; height: 9; radius: 4.5
            color: talon.bypassed ? "#5a1512" : "#e8402f"
            border.color: talon.bypassed ? "#3a0d0b" : "#ff8a7a"
        }
    }
    FaceVu {
        id: meter
        objectName: "faceVu"
        x: 502; y: 30; width: 180; height: 96
        readonly property var gr: talon.face.meter("gain_reduction")
        readonly property var out: talon.face.meter("output")
        off: talon.meterView === 3
        valid: talon.meterView === 0 ? gr.valid === true : out.valid === true
        value: talon.meterView === 0 ? -gr.value : talon.face.outputVu(out.value, talon.meterRef)
        caption: talon.meterView === 0 ? "GAIN REDUCTION"
                                       : "OUT +" + talon.meterRef + " (0 dBu = -18 dBFS)"
    }
    Text {
        x: 502; y: 134
        text: "PEAK LIMITING AMPLIFIER"; color: talon.white
        font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 2 }
    }
    Text {
        x: 502; y: 143
        text: "AS-1176"; color: talon.white
        font { family: Theme.fontFamily; pixelSize: 15; weight: Font.Black; letterSpacing: 2.4 }
    }

    Text {
        x: 701; y: 13
        text: "METER"; color: talon.white
        font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.6 }
    }
    FaceButtons {
        name: "meter"
        x: 704; y: 28
        labelsLeft: false
        labels: ["GR", "+8", "+4", "OFF"]
        steps: [0, 1, 2, 3]
        redValue: 3
        labelPx: 10
        ink: talon.white
        pressed: (value) => talon.meterView === value
        onPicked: (value, modifiers) => talon.meterView = value
    }

    FaceToggle {
        face: talon.face; param: "link"
        x: 788 - width / 2; y: 16
        downLabel: "LINK"; ink: talon.white; labelPx: 10
    }
    FaceToggle {
        face: talon.face; param: "external_sc"
        x: 836 - width / 2; y: 16
        downLabel: "KEY"; ink: talon.white; labelPx: 10
    }
    FaceToggle {
        objectName: "facePower"
        face: talon.face
        x: 788 - width / 2; y: 88
        // Up is bypassed here: the lever says BYPASS, not POWER.
        up: talon.bypassed
        downLabel: "BYPASS"; ink: talon.white; labelPx: 10
        hint: talon.bypassed ? "Bypassed. Click to process" : "Processing. Click to bypass"
        onFlipped: talon.bypassClicked()
    }
    FaceKnob {
        face: talon.face; param: "mix"
        x: 836 - size / 2; y: 116 - size / 2
        look: "knurled"; size: 22; ticks: false
    }
    Value { param: "mix"; x: 836 - width / 2; y: 129; color: talon.white }
    Text {
        x: 836 - width / 2; y: 141
        text: "MIX"; color: talon.white
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1.6 }
    }
}
