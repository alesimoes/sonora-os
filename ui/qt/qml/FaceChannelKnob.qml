// SPDX-License-Identifier: GPL-3.0-or-later
//
// A capped knob of AS Channel, placed by its centre (the design's figures
// are centres), with its scale anchored away from it.
import QtQuick
import Sonora

FaceKnob {
    required property ConsoleSkin skin
    property real cx: 0
    property real cy: 0
    x: cx - size / 2
    y: cy - size / 2
    look: "cap"
    anchored: true
    markPx: 9
    markRadius: size / 2 + 7
    ink: skin.ink
}
