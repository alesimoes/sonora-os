// SPDX-License-Identifier: GPL-3.0-or-later
//
// The second rack of AS Tube EQ's faceplate (FaceplateAurea.qml): the mid
// section, under the program section on the same sheet (ADR-0390). Three
// pairs of a frequency selector and an amount: LOW PEAK, DIP and HIGH PEAK,
// and MID IN, which takes the rack out of circuit and leaves the program
// section as it is. Frequencies are printed in thousands of cycles.
import QtQuick
import Sonora

Item {
    id: mid
    required property FaceBridge face
    property color ink: "#efe6c8"
    readonly property var ten: ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"]
    // A plug-in that does not report the switch has nothing out of circuit.
    readonly property bool inCircuit: !face.has("mid_in") || face.now("mid_in").step !== 0

    objectName: "faceAureaMid"
    width: 900
    height: 150

    // The seam between the two units.
    Rectangle { width: parent.width; height: 1; color: "#70000000" }
    Rectangle { y: 1; width: parent.width; height: 1; color: "#30ffffff" }

    Column {
        x: 120 - width / 2; y: 52
        spacing: 3
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "MID RANGE"; color: mid.ink
            font { family: Theme.fontFamily; pixelSize: 13; weight: Font.Bold; letterSpacing: 1.6 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "PEAK - DIP - PEAK"; color: mid.ink
            font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.2 }
        }
    }
    FaceToggle {
        face: mid.face; param: "mid_in"; mini: true
        x: 232 - width / 2; y: 40
        upLabel: "MID IN"; ink: mid.ink; labelPx: 10
    }

    Repeater {
        model: [{ name: "LOW PEAK", freq: "mid_lo_freq", amount: "mid_lo_boost", what: "BOOST",
                  selX: 315, knobX: 412, size: 46, spread: 70, marks: [".2", ".3", ".5", ".7", "1"] },
                { name: "DIP", freq: "mid_dip_freq", amount: "mid_dip", what: "ATTEN",
                  selX: 520, knobX: 620, size: 60, spread: 140,
                  marks: [".2", ".3", ".5", ".7", "1", "1.5", "2", "3", "4", "5", "7"] },
                { name: "HIGH PEAK", freq: "mid_hi_freq", amount: "mid_hi_boost", what: "BOOST",
                  selX: 725, knobX: 815, size: 46, spread: 70, marks: ["1.5", "2", "3", "4", "5"] }]
        Item {
            id: section
            required property var modelData
            opacity: mid.inCircuit ? 1 : 0.6
            Text {
                x: (section.modelData.selX + section.modelData.knobX - width) / 2; y: 6
                text: section.modelData.name; color: mid.ink
                font { family: Theme.fontFamily; pixelSize: 10; weight: Font.DemiBold; letterSpacing: 1.4 }
            }
            FaceSelector {
                face: mid.face; param: section.modelData.freq
                size: section.modelData.size
                x: section.modelData.selX - size / 2; y: 78 - size / 2
                marks: section.modelData.marks; spread: section.modelData.spread; ink: mid.ink; markPx: 10
            }
            Text {
                x: section.modelData.selX - width / 2; y: 127
                text: "KCS"; color: mid.ink
                font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.4 }
            }
            FaceKnob {
                face: mid.face; param: section.modelData.amount
                x: section.modelData.knobX - size / 2; y: 74 - size / 2
                look: "fluted"; size: 54
                marks: mid.ten; ticks: false
                markPx: 10; markRadius: 40; ink: mid.ink
            }
            Text {
                x: section.modelData.knobX - width / 2; y: 127
                text: section.modelData.what; color: mid.ink
                font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.4 }
            }
        }
    }
}
