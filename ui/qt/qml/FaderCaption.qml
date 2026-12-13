// SPDX-License-Identifier: GPL-3.0-or-later
//
// Over the fader's scale, as the meter's caption is over the meter: what has
// the fader when a volume lane plays on it as an offset (ADR-0373): AUTO.
import QtQuick
import Sonora

Text {
    required property Item strip
    objectName: strip.isBus ? "" : "autoCaption" + strip.track
    visible: strip.laneFader
    text: "AUTO"
    color: strip.laneColour
    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold
           letterSpacing: 0.5 }
}
