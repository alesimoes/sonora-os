// SPDX-License-Identifier: GPL-3.0-or-later
//
// One figure of the Sonora Loudness faceplate in a dark window, lit like a
// seven-segment readout: what it measures printed above, the unit beside it.
// With no reading it shows two dashes, dim; a number held from before the
// engine went would read as a live level.
import QtQuick
import Sonora

Item {
    id: fig
    property string caption
    property string unit
    property string text: "--"
    property bool valid: false
    property color tone: "#ffcf6a"
    property int digitPx: Theme.textDisplay
    property color ink: "#aeb5ae"
    implicitWidth: 150
    implicitHeight: 70

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: "#0b0d0e"
        border.color: "#000000"
    }
    PlateLabel {
        x: Theme.space2; y: Theme.space1 + 1
        text: fig.caption
        ink: fig.ink
    }
    Text {
        objectName: "ledFigureValue"
        anchors { left: parent.left; right: unitText.left; bottom: parent.bottom
                  leftMargin: Theme.space2; rightMargin: Theme.space1; bottomMargin: Theme.space1 }
        horizontalAlignment: Text.AlignRight
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: Theme.textBody
        text: fig.valid ? fig.text : "--"
        color: fig.valid ? fig.tone : Qt.rgba(fig.tone.r, fig.tone.g, fig.tone.b, 0.25)
        font { family: Theme.fontFamily; pixelSize: fig.digitPx; weight: Font.DemiBold; features: { "tnum": 1 } }
    }
    Text {
        id: unitText
        anchors { right: parent.right; bottom: parent.bottom; rightMargin: Theme.space2; bottomMargin: Theme.space2 }
        text: fig.unit
        color: fig.ink
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
