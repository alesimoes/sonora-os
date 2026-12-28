// SPDX-License-Identifier: GPL-3.0-or-later
//
// The name plate on a head's front: our name, and what the head is under it.
import QtQuick
import Sonora

Rectangle {
    id: plate
    property string product
    property string line
    property color trim: "#9fa2a8"

    objectName: "faceHeadPlate"
    width: 240
    height: 56
    radius: 4
    color: "#101010"
    border.color: trim
    border.width: 1.5

    Text {
        objectName: "faceHeadProduct"
        x: 8; y: 6; width: plate.width - 16; height: 30
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 12
        text: plate.product
        color: "#ece9e2"
        font { family: Theme.fontFamily; pixelSize: 24; weight: Font.Bold; letterSpacing: 2 }
    }
    Text {
        x: 8; y: 38; width: plate.width - 16
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: plate.line.toUpperCase()
        color: "#a9a69e"
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 3 }
    }
}
