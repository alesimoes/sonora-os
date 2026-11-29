// SPDX-License-Identifier: GPL-3.0-or-later
//
// SN-Lume: the faceplate of our optical levelling amplifier
// (plugins/native/opto), drawn from docs/images/plugins/mockups/sn-lume: a
// flat grey-green 3U panel, one big pointer knob each side of a centred VU,
// bat toggles at the corners. Our own name and lettering; nothing here is a
// brand's. The controls are the panel's parameters (FaceBridge); the meter
// selector is a view of the meter, not a parameter, and POWER is the
// insert's bypass.
import QtQuick
import Sonora

FacePanel {
    id: lume
    required property FaceBridge face
    // The insert's bypass, and the click on POWER.
    property bool bypassed: false
    signal bypassClicked()
    // Every parameter this panel carries: the generic panel lists the rest.
    readonly property var covered: ["peak_reduction", "gain", "mode", "link", "external_sc", "emphasis", "mix"]
    // What the needle reads: 0 gain reduction, 1 output level.
    property int meterView: 0

    objectName: "faceplate_lume"
    paintTop: "#cdd2cf"
    paintBottom: "#bcc2bf"
    ink: "#2a2c2e"
    screws: [[68, 20], [840, 18], [547, 40], [53, 229], [320, 229], [584, 229], [863, 229], [452, 174]]

    // The wordmark: ours, plain, one straight rule.
    Text {
        x: 78; y: 38
        text: "SN-LUME"
        color: "#8f1f24"
        font { family: Theme.fontFamily; pixelSize: 24; weight: Font.Bold; letterSpacing: 1 }
    }
    Rectangle { x: 78; y: 68; width: 128; height: 1.5; color: "#8f1f24" }
    Text {
        x: 79; y: 73
        text: "SONORA ENGINEERING"
        color: "#8f1f24"
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.6 }
    }
    Text {
        x: 226; y: 46
        text: "LEVELING AMPLIFIER\nOPTO SERIES"
        lineHeight: 1.5
        color: lume.ink
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1 }
    }
    // The neutral round emblem over the meter.
    Rectangle {
        x: 442; y: 14; width: 20; height: 20; radius: 10
        color: "#1d1f20"; border.color: "#d9dcda"; border.width: 1.5
        Text {
            anchors.centerIn: parent
            text: "SN"; color: "#f1f2f3"
            font { family: Theme.fontFamily; pixelSize: 8; weight: Font.Bold }
        }
    }

    FaceToggle {
        face: lume.face; param: "mode"
        x: 77 - width / 2; y: 132
        upLabel: "LIMIT"; downLabel: "COMPRESS"; ink: lume.ink
    }
    FaceToggle {
        face: lume.face; param: "link"
        x: 128 - width / 2; y: 132
        upLabel: "STEREO"; downLabel: "DUAL"; ink: lume.ink
    }

    FaceKnob {
        face: lume.face; param: "gain"
        x: 248 - size / 2; y: 147 - size / 2
        look: "pointer"; size: 56
        marks: ["10", "20", "30", "40", "50", "60", "70", "80", "90", "100"]
        radialMarks: true; markRadius: 45; ink: lume.ink
    }
    Text {
        x: 248 - width / 2; y: 207
        text: "GAIN"; color: lume.ink
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.6 }
    }

    FaceVu {
        id: meter
        objectName: "faceVu"
        x: 355; y: 50
        wordmark: "SN-LUME"
        readonly property var gr: lume.face.meter("gain_reduction")
        readonly property var out: lume.face.meter("output")
        valid: lume.meterView === 0 ? gr.valid === true : out.valid === true
        // Output: 0 VU at -18 dBFS, which the dial says.
        value: lume.meterView === 0 ? -gr.value : out.value + 18
        caption: lume.meterView === 0 ? "GAIN REDUCTION" : "OUTPUT, 0 VU = -18 dBFS"
    }

    FaceToggle {
        face: lume.face; param: "external_sc"; mini: true
        x: 404 - width / 2; y: 180
        upLabel: "EXT KEY"; ink: lume.ink; labelPx: 8
    }
    FaceKnob {
        face: lume.face; param: "emphasis"
        x: 452 - size / 2; y: 203 - size / 2
        look: "mini"; size: 20; ticks: false
    }
    Text {
        x: 452 - width / 2; y: 222
        text: "EMPHASIS"; color: lume.ink
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1 }
    }
    FaceKnob {
        face: lume.face; param: "mix"
        x: 500 - size / 2; y: 203 - size / 2
        look: "mini"; size: 20; ticks: false
    }
    Text {
        x: 500 - width / 2; y: 222
        text: "MIX"; color: lume.ink
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1 }
    }

    FaceKnob {
        face: lume.face; param: "peak_reduction"
        x: 651 - size / 2; y: 147 - size / 2
        look: "pointer"; size: 56
        marks: ["0", "10", "20", "30", "40", "50", "60", "70", "80", "90", "100"]
        radialMarks: true; markRadius: 45; ink: lume.ink
    }
    Text {
        x: 651 - width / 2; y: 207
        text: "PEAK REDUCTION"; color: lume.ink
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.6 }
    }

    // The meter selector: a view of the meter, two printed positions.
    Item {
        id: selector
        objectName: "faceMeterSelect"
        x: 776 - 26; y: 88 - 26; width: 52; height: 52
        Text {
            x: -34; y: -22
            text: "GAIN REDUCTION"; color: lume.ink
            opacity: lume.meterView === 0 ? 1 : 0.7
            font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1
                   weight: lume.meterView === 0 ? Font.Bold : Font.Normal }
        }
        Text {
            x: 56; y: -22
            text: "OUTPUT"; color: lume.ink
            opacity: lume.meterView === 1 ? 1 : 0.7
            font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1
                   weight: lume.meterView === 1 ? Font.Bold : Font.Normal }
        }
        Rectangle {
            anchors.centerIn: parent
            width: 52; height: 52; radius: 26
            border.color: "#000000"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#3a3a3c" }
                GradientStop { position: 1.0; color: "#0a0a0a" }
            }
            rotation: lume.meterView === 0 ? -35 : 35
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: -3; width: 8; height: 11; radius: 1; color: "#101010" }
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: -1; width: 2.5; height: 24; radius: 1; color: "#f4f1e6" }
        }
        MouseArea {
            id: selectorArea
            anchors { fill: parent; margins: -8 }
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: lume.meterView = lume.meterView === 0 ? 1 : 0
        }
        Tip {
            scale: 1 / lume.face.drawScale
            transformOrigin: Item.Top
            text: "The meter shows " + (lume.meterView === 0 ? "gain reduction" : "the output level") + ". Click to change"
            shown: selectorArea.containsMouse
            delay: 500
        }
    }
    FaceToggle {
        objectName: "facePower"
        face: lume.face
        x: 776 - width / 2; y: 132
        up: !lume.bypassed
        upLabel: "ON"; downLabel: "POWER"; ink: lume.ink
        hint: lume.bypassed ? "Bypassed. Click to process" : "Processing. Click to bypass"
        onFlipped: lume.bypassClicked()
    }
}
