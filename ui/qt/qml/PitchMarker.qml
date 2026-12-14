// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Pitch" beside a track's inserts: the track has pitch edits, and a click
// reopens the editor on them. It is not a plug-in and takes no slot.
import QtQuick
import Sonora

Rectangle {
    id: marker
    signal clicked()

    width: word.implicitWidth + 2 * Theme.space1
    height: 14
    radius: Theme.radiusSmall
    color: area.containsMouse ? Theme.hover : Theme.raised
    border.width: 1
    border.color: Theme.accent

    Text {
        id: word
        anchors.centerIn: parent
        text: "Pitch"
        color: Theme.accent
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: marker.clicked()
    }
    Hint { text: "This track has pitch edits: open the Pitch Editor" }
}
