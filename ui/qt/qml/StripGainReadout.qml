// SPDX-License-Identifier: GPL-3.0-or-later
//
// The gain readout under a channel strip's fader (out of ChannelStrip.qml):
// the value, its unit beside it, and a click to type one. In a trim mode it
// says the trim, as an offset, and is not typed. It reads the strip
// (`strip`) and owns none of its state.
import QtQuick
import Sonora

Rectangle {
    required property Item strip
    id: readout
    height: 18
    radius: Theme.radiusSmall
    color: Theme.sunken
    ValueField {
        id: gainField
        objectName: strip.isBus ? "busGainValue" : "gainValue" + strip.track
        anchors.fill: parent
        shell: strip.shell
        // Under a volume lane, the level that plays: the fader plus the
        // lane's offset (ADR-0373); a typed value is still the fader.
        text: strip.session.gainText(strip.laneFader && strip.mixer.rideTrack !== strip.track
                                     ? strip.effectiveGain : strip.shownGain)
        textColour: strip.laneFader ? strip.laneColour
                    : strip.shownGain > 0.05 ? Theme.caution : Theme.text
        editable: strip.mixer !== null
        onSubmitted: (t) => { if (strip.mixer.setGainText(strip.track, t)) gainField.finish() }
    }
    // The unit, beside the number and not in it: the field's text stays
    // what is typed. Not on a narrow strip, nor over a trim's own words.
    Text {
        objectName: strip.isBus ? "busGainUnit" : "gainUnit" + strip.track
        visible: !gainField.editing && strip.width >= 80
        anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
        text: "dB"
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
    }
}
