// SPDX-License-Identifier: GPL-3.0-or-later
//
// The title of a group of controls on a head's panel: the word in a gap of a
// line `width` wide.
import QtQuick
import Sonora

Item {
    id: header
    property string title
    property color ink: "#101113"
    width: 120
    height: 12

    Repeater {
        model: 2
        Rectangle {
            required property int index
            x: index === 0 ? 0 : header.width - width
            y: header.height / 2
            width: Math.max(0, (header.width - word.width) / 2 - 4)
            height: 1
            color: header.ink
            opacity: 0.6
        }
    }
    Text {
        id: word
        anchors.centerIn: parent
        width: Math.min(implicitWidth, header.width)
        elide: Text.ElideRight
        text: header.title
        color: header.ink
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
    }
}
