// SPDX-License-Identifier: GPL-3.0-or-later
//
// A 16 px badge that names a track's kind (and its width) in one glance, for
// the Edit track header and the Mix strip. The letter is the kind, the colour
// is the kind token, so a Bus never reads as an Aux. Stereo adds a second
// letter-width ("2") only through `stereo`; mono stays a single glyph.
import QtQuick
import Sonora

Rectangle {
    id: badge
    // "audio", "aux", "bus", "master" or "midi"; anything else shows "?".
    property string kind: "audio"
    property bool stereo: false

    readonly property color kindColour: kind === "aux" ? Theme.kindAux
        : kind === "bus" ? Theme.kindBus
        : kind === "master" ? Theme.kindMaster
        : kind === "midi" ? Theme.kindMidi : Theme.kindAudio
    readonly property string letter: kind === "aux" ? "A" : kind === "bus" ? "B"
        : kind === "master" ? "M" : kind === "midi" ? "♪" : kind === "audio" ? (stereo ? "S" : "M") : "?"

    implicitWidth: Theme.kindBadgeSize
    implicitHeight: Theme.kindBadgeSize
    radius: Theme.radiusSmall
    color: "transparent"
    border.width: 1
    border.color: kindColour

    Text {
        anchors.centerIn: parent
        text: badge.letter
        color: badge.kindColour
        font.pixelSize: Theme.textCaption
        font.bold: true
        font.family: Theme.fontFamily
    }
}
