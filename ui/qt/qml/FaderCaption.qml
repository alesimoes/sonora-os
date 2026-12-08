// SPDX-License-Identifier: GPL-3.0-or-later
//
// Over the fader's scale, as the meter's caption is over the meter: what has
// the fader when it is not the static volume. TRIM: it is the trim fader.
// AUTO: the volume lane plays under it.
import QtQuick
import Sonora

Text {
    required property Item strip
    objectName: strip.isBus ? "" : (strip.trimMode ? "trimCaption" : "autoCaption") + strip.track
    visible: strip.trimMode || strip.laneFader
    text: strip.trimMode ? "TRIM" : "AUTO"
    color: strip.trimMode ? Theme.automationTrim : strip.laneColour
    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold
           letterSpacing: 0.5 }
}
