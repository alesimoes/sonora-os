// SPDX-License-Identifier: GPL-3.0-or-later
//
// A 16 px badge that says what kind of strip or track this is: audio, aux,
// bus, master or midi. MINIMAL VERSION for the Mix strip (usability pass 1,
// slice M2): slice K (feat/ui-usability-dialogs) owns the shared component
// and the `kind.*` colour tokens in theme.h; when it lands, its file
// replaces this one and the colours move to Theme. Same API: `kind` and
// `channels` (1 mono, 2 stereo; stereo is the wider badge).
import QtQuick
import Sonora

Rectangle {
    id: b
    property string kind: "audio"
    property int channels: 1
    readonly property color tint: kind === "aux" ? "#d98c4a"
                                  : kind === "bus" ? "#7a8cf0"
                                  : kind === "master" ? "#d4d8de"
                                  : kind === "midi" ? "#b07cf0"
                                  : "#4fb3d9"
    readonly property string glyph: kind === "aux" ? "AUX"
                                    : kind === "bus" ? "BUS"
                                    : kind === "master" ? "M"
                                    : kind === "midi" ? "MIDI"
                                    : "A"

    implicitHeight: 16
    implicitWidth: Math.max(channels === 2 ? 24 : 16, label.implicitWidth + 2 * Theme.space1)
    width: implicitWidth
    height: implicitHeight
    radius: Theme.radiusSmall
    color: Qt.rgba(tint.r, tint.g, tint.b, 0.25)
    border.width: 1
    border.color: tint
    Accessible.name: kind

    Text {
        id: label
        anchors.centerIn: parent
        text: b.glyph
        color: b.tint
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold }
    }
}
