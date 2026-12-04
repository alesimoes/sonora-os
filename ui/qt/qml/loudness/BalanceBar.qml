// SPDX-License-Identifier: GPL-3.0-or-later
//
// A centre-zero bar of the Sonora Loudness faceplate: the left-right balance or
// the mid-side balance, the lit stretch growing from the middle mark towards
// the louder side. The numbers beside it are decibels; with no reading the bar
// is dark and says so.
import QtQuick
import Sonora

Item {
    id: bal
    property string caption
    property string leftText: "L"
    property string rightText: "R"
    property double value: 0        // -1 .. +1 across the bar
    property bool valid: false
    property string valueText: "--"
    property color tone: Theme.accent
    property color ink: "#aeb5ae"
    implicitHeight: 24

    PlateLabel {
        id: cap
        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
        width: 76
        text: bal.caption
        ink: bal.ink
    }
    Rectangle {
        id: well
        anchors { left: cap.right; right: readout.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
        height: 10
        radius: 2
        color: "#0b0d0e"
        border.color: "#000000"
        Rectangle {
            visible: bal.valid
            x: bal.value < 0 ? parent.width / 2 + bal.value * parent.width / 2 : parent.width / 2
            width: Math.max(2, Math.abs(bal.value) * parent.width / 2)
            height: parent.height; radius: 2
            color: bal.tone
        }
        Rectangle { x: parent.width / 2 - 1; y: -2; width: 2; height: parent.height + 4; color: "#e8ece6" }
        Text {
            anchors { left: parent.left; leftMargin: 3; verticalCenter: parent.verticalCenter }
            text: bal.leftText; color: "#6c726c"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
        Text {
            anchors { right: parent.right; rightMargin: 3; verticalCenter: parent.verticalCenter }
            text: bal.rightText; color: "#6c726c"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
    }
    Text {
        id: readout
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        width: 64
        horizontalAlignment: Text.AlignRight
        text: bal.valid ? bal.valueText + " dB" : "--"
        color: bal.valid ? "#ffcf6a" : "#5a5f5a"
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold; features: { "tnum": 1 } }
    }
}
