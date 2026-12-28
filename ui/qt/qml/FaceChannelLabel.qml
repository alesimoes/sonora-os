// SPDX-License-Identifier: GPL-3.0-or-later
//
// A printed word of AS Channel, centred on `cx` with its top at `y`.
import QtQuick
import Sonora

Text {
    required property ConsoleSkin skin
    property real cx: 0
    property int px: 9
    x: Math.round(cx - implicitWidth / 2)
    color: skin.ink
    font { family: Theme.fontFamily; pixelSize: px; weight: Font.Bold; letterSpacing: 0.6 }
}
