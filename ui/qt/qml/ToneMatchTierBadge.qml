// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tier a result reached (docs/design/tone-match-neural.md 2.1): Exact
// capture, Matched, Approximate or Not reached. The shape differs as well as
// the colour (Matched is an outline), so colour is never the only cue. The
// word is the measurement's, supplied by the model; this only draws it.
import QtQuick
import Sonora

Rectangle {
    id: b
    // {key: exact | matched | approximate | not_reached, text: "EXACT CAPTURE"}
    property var badge: ({ key: "not_reached", text: "" })
    // The library row's smaller badge (96 x 20, text 10).
    property bool small: false
    readonly property string key: badge ? badge.key : ""

    visible: key.length > 0
    width: small ? 96 : 128
    height: small ? 20 : 24
    radius: Theme.radius
    color: key === "exact" ? Theme.toneWithin
         : key === "matched" ? Theme.raised
         : key === "approximate" ? Theme.toneClose
         : Theme.toneBeyond
    border.width: key === "matched" ? 1 : 0
    border.color: Theme.toneWithin

    Text {
        anchors.centerIn: parent
        text: b.badge ? b.badge.text : ""
        color: b.key === "matched" ? Theme.text : Theme.textOnAccent
        font { family: Theme.fontFamily; pixelSize: b.small ? 10 : Theme.textSmall; weight: Font.Bold }
    }
}
