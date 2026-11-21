// SPDX-License-Identifier: GPL-3.0-or-later
//
// A verdict chip of the Master Assistant (docs/design/master-assistant-window.md
// 4.3): the word always goes with the colour, never the colour alone.
import QtQuick
import Sonora

Rectangle {
    id: chip
    property string word: ""
    property string tone: "none"
    visible: word.length > 0
    width: Math.max(72, label.implicitWidth + 2 * Theme.space2)
    height: 20
    radius: Theme.radiusSmall
    color: tone === "within" ? Theme.toneWithin
           : tone === "close" ? Theme.toneClose
           : tone === "beyond" ? Theme.toneBeyond : Theme.raised
    Text {
        id: label
        anchors.centerIn: parent
        text: chip.word
        color: Theme.textOnAccent
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
    }
}
