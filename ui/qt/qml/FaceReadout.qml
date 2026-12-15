// SPDX-License-Identifier: GPL-3.0-or-later
//
// The readout window of a faceplate whose unit generates something and has no
// gain reduction to show (AS Sub): a three-digit number in segment lettering
// (the frequency it follows) and a ten-lamp level bar beside it. Both read
// meters the plug-in declares, by id.
//
// With no frame, or a number of zero (nothing is being followed), the digits
// read "---" and the bar is dark: a number resting at the last value would
// read as a signal that is no longer there (a control that lies).
import QtQuick
import Sonora

Item {
    id: win
    required property FaceBridge face
    property string numberId: ""
    property string barId: ""
    property string unit: "Hz"
    property string caption: ""
    property real barMin: -60
    property real barMax: 6
    property color ink: "#e9e2cf"
    implicitWidth: 170
    implicitHeight: 95

    readonly property var numberMeter: face.meterValues[numberId]
    readonly property var barMeter: face.meterValues[barId]
    readonly property bool followed: numberMeter !== undefined && numberMeter.valid === true && numberMeter.value >= 1
    readonly property bool levelValid: barMeter !== undefined && barMeter.valid === true
    readonly property int lamps: 10
    // Lamps lit: the bar's range split into ten steps; none for an invalid or silent reading.
    readonly property int lit: !levelValid ? 0
        : Math.max(0, Math.min(lamps, Math.ceil((barMeter.value - barMin) / (barMax - barMin) * lamps)))

    Rectangle {
        objectName: "faceReadoutWindow"
        x: 0; y: 8; width: 118; height: 60; radius: 3
        color: "#0e0e12"; border.color: "#050507"
        Text {
            objectName: "faceReadoutNumber"
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -6
            text: win.followed ? Math.round(win.numberMeter.value).toString().padStart(3, " ") : "---"
            color: win.followed ? "#b79bff" : "#3a3450"
            font { family: "monospace"; pixelSize: 34; weight: Font.Bold; letterSpacing: 2 }
        }
        Text {
            x: parent.width - width - 8; y: parent.height - height - 5
            text: win.unit
            color: win.ink; opacity: 0.7
            font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.4 }
        }
    }
    Text {
        x: 0; y: 74
        text: win.caption
        color: win.ink; opacity: 0.8
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.4 }
    }
    // The level bar: lowest lamp at the bottom.
    Column {
        objectName: "faceReadoutBar"
        x: 134; y: 8
        spacing: 2
        Repeater {
            model: win.lamps
            Rectangle {
                required property int index
                readonly property int from_bottom: win.lamps - 1 - index
                width: 22; height: 4.4; radius: 1
                color: from_bottom < win.lit
                           ? (from_bottom >= 8 ? "#e8402f" : "#8a63e8") : "#2a2538"
            }
        }
    }
}
