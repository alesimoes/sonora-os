// SPDX-License-Identifier: GPL-3.0-or-later
//
// A legend printed on the Sonora Loudness faceplate: small capitals, spaced out,
// the colour of ink on a dark panel.
import QtQuick
import Sonora

Text {
    property color ink: "#aeb5ae"
    color: ink
    font {
        family: Theme.fontFamily
        pixelSize: Theme.textOverline
        letterSpacing: 1.2
        weight: Font.DemiBold
        capitalization: Font.AllUppercase
    }
}
