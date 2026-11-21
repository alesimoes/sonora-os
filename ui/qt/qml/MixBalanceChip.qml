// SPDX-License-Identifier: GPL-3.0-or-later
//
// A verdict chip (docs/design/mix-balance-window.md 2.5): the word and the
// residual in the verdict token's colour, text on accent. The word is always
// drawn, so colour is never the only cue; the width is fixed and the text is
// elided with its full value in the tooltip.
import QtQuick
import Sonora

Rectangle {
    id: chip
    property string tone: "none"
    property string label: ""
    readonly property color toneColour: tone === "within" ? Theme.toneWithin
                                        : tone === "close" ? Theme.toneClose
                                        : tone === "beyond" ? Theme.toneBeyond : Theme.borderStrong
    width: 96
    height: 20
    radius: 4
    visible: label.length > 0
    color: toneColour
    Text {
        anchors { fill: parent; leftMargin: Theme.space1; rightMargin: Theme.space1 }
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: chip.label
        color: Theme.textOnAccent
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold; features: { "tnum": 1 } }
    }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true }
    Tip { text: chip.label; shown: area.containsMouse }
}
