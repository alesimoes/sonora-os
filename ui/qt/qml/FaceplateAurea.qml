// SPDX-License-Identifier: GPL-3.0-or-later
//
// SN-Aurea: the faceplate of our passive program equalizer
// (plugins/native/passiveeq), drawn from
// docs/images/plugins/mockups/sn-aurea: a blue-grey 3U panel, four fluted
// knobs in the top row (boost and atten for the low and the high section),
// the two frequency selectors with paddle handles and BANDWIDTH between them
// below, the high-cut frequency selector at the top right. No meter: the
// levels are the host's, beside the panel. Our own name and lettering;
// nothing here is a brand's.
//
// BANDWIDTH is printed 0 (sharp) to 10 (broad) and turns against the
// parameter, whose greatest Q is the sharpest. IN is the insert's bypass:
// up, the equalizer is in circuit and the lamp is lit.
import QtQuick
import Sonora

FacePanel {
    id: aurea
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: ["lf_boost", "lf_atten", "lf_freq", "hf_boost", "hf_q", "hf_freq", "hf_atten",
                                    "hf_atten_freq", "iron", "drive", "output"]
    readonly property color cream: "#efe6c8"
    readonly property var ten: ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"]

    objectName: "faceplate_aurea"
    ears: false
    paintTop: "#628396"
    paintBottom: "#4f7083"
    ink: cream
    screws: [[67, 45], [840, 46], [37, 214], [829, 214]]

    // Rack slots in the four corners of the one sheet.
    Repeater {
        model: [[5, 40], [881, 40], [5, 184], [881, 184]]
        Rectangle {
            required property var modelData
            x: modelData[0]; y: modelData[1]; width: 14; height: 25; radius: 6
            color: "#10161a"
        }
    }

    // The nameplate: four short centred lines.
    Column {
        x: 120 - width / 2; y: 53
        spacing: 3
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "SN-AUREA"; color: aurea.cream
            font { family: Theme.fontFamily; pixelSize: 13; weight: Font.Bold; letterSpacing: 1.6 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "PROGRAM EQUALIZER"; color: aurea.cream
            font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.2 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "SONORA ENGINEERING"; color: aurea.cream
            font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.2 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "NATIVE SERIES"; color: aurea.cream
            font { family: Theme.fontFamily; pixelSize: 7; letterSpacing: 1.2 }
        }
    }

    // The top row: BOOST and ATTEN of the low section, then of the high.
    Repeater {
        model: [{ key: "lf_boost", name: "BOOST", cx: 283 }, { key: "lf_atten", name: "ATTEN", cx: 400 },
                { key: "hf_boost", name: "BOOST", cx: 553 }, { key: "hf_atten", name: "ATTEN", cx: 662 }]
        Item {
            id: slot
            required property var modelData
            Text {
                x: slot.modelData.cx - width / 2; y: 4
                text: slot.modelData.name; color: aurea.cream
                font { family: Theme.fontFamily; pixelSize: 8; weight: Font.DemiBold; letterSpacing: 1.4 }
            }
            FaceKnob {
                face: aurea.face; param: slot.modelData.key
                x: slot.modelData.cx - size / 2; y: 73 - size / 2
                look: "fluted"; size: 62
                marks: aurea.ten; ticks: false
                markPx: 10; markRadius: 46; ink: aurea.cream
            }
        }
    }
    // Which section each pair belongs to, under the pair.
    Text {
        x: 341 - width / 2; y: 122
        text: "CPS"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.4 }
    }
    Text {
        x: 607 - width / 2; y: 116
        text: "KCS"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.4 }
    }

    // Our additions, small, under the nameplate.
    FaceKnob {
        face: aurea.face; param: "drive"
        x: 75 - size / 2; y: 190 - size / 2
        look: "mini"; size: 24; ticks: false
    }
    Text {
        x: 75 - width / 2; y: 225
        text: "DRIVE"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.2 }
    }
    FaceKnob {
        face: aurea.face; param: "output"
        x: 129 - size / 2; y: 190 - size / 2
        look: "mini"; size: 24; ticks: false
    }
    Text {
        x: 129 - width / 2; y: 225
        text: "OUTPUT"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.2 }
    }
    FaceToggle {
        face: aurea.face; param: "iron"; mini: true
        x: 181 - width / 2; y: 136
        upLabel: "IRON"; ink: aurea.cream; labelPx: 8
    }
    FaceToggle {
        objectName: "facePower"
        face: aurea.face
        x: 230 - width / 2; y: 132
        up: !aurea.bypassed
        upLabel: "IN"; ink: aurea.cream; labelPx: 8
        hint: aurea.bypassed ? "Out of circuit (bypassed). Click to put it in" : "In circuit. Click to bypass"
        onFlipped: aurea.bypassClicked()
    }

    FaceSelector {
        face: aurea.face; param: "lf_freq"
        x: 345 - size / 2; y: 183 - size / 2
        marks: ["20", "30", "60", "100"]; spread: 55; ink: aurea.cream; markPx: 9
    }
    Text {
        x: 345 - width / 2; y: 230
        text: "LOW FREQUENCY"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; weight: Font.DemiBold; letterSpacing: 1.4 }
    }
    FaceKnob {
        face: aurea.face; param: "hf_q"; invert: true
        x: 477 - size / 2; y: 176 - size / 2
        look: "fluted"; size: 58
        marks: aurea.ten; ticks: false
        markPx: 9; markRadius: 43; ink: aurea.cream
    }
    Text {
        x: 425 - width / 2; y: 222
        text: "SHARP"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 7; letterSpacing: 1 }
    }
    Text {
        x: 529 - width / 2; y: 222
        text: "BROAD"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 7; letterSpacing: 1 }
    }
    Text {
        x: 477 - width / 2; y: 230
        text: "BANDWIDTH"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; weight: Font.DemiBold; letterSpacing: 1.4 }
    }
    FaceSelector {
        face: aurea.face; param: "hf_freq"
        x: 607 - size / 2; y: 183 - size / 2
        marks: ["3", "4", "5", "8", "10", "12", "16"]; spread: 100; ink: aurea.cream; markPx: 9
    }
    Text {
        x: 607 - width / 2; y: 230
        text: "HIGH FREQUENCY"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; weight: Font.DemiBold; letterSpacing: 1.4 }
    }

    Text {
        x: 774 - width / 2; y: 5
        text: "ATTEN SEL"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; weight: Font.DemiBold; letterSpacing: 1.4 }
    }
    FaceSelector {
        face: aurea.face; param: "hf_atten_freq"
        x: 774 - size / 2; y: 72 - size / 2
        marks: ["5", "10", "20"]; spread: 45; ink: aurea.cream; markPx: 9
    }
    Text {
        x: 774 - width / 2; y: 116
        text: "KCS"; color: aurea.cream
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.4 }
    }
    // The pilot lamp: lit while the equalizer is in circuit.
    Rectangle {
        objectName: "faceLamp"
        x: 714; y: 118; width: 16; height: 16; radius: 8
        color: "#c8cbce"; border.color: "#6b6e72"
        Rectangle {
            anchors.centerIn: parent
            width: 10; height: 10; radius: 5
            color: aurea.bypassed ? "#5a1512" : "#e8402f"
            border.color: aurea.bypassed ? "#3a0d0b" : "#ff8a7a"
        }
    }
}
