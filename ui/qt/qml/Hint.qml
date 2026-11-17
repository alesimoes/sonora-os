// SPDX-License-Identifier: GPL-3.0-or-later
//
// A hover hint for the control it sits in: the full words for a label that
// had to be short. Put one inside the control; it shows under it.
import QtQuick
import Sonora

Rectangle {
    id: tip
    property string text
    readonly property bool hovered: hover.hovered
    visible: hovered && text.length > 0
    z: 10
    x: Math.min(0, tip.parent.parent.width - width - parent.x)
    y: parent.height + 2
    width: words.implicitWidth + 2 * Theme.space2
    height: words.implicitHeight + Theme.space1
    color: Theme.raised
    border.color: Theme.borderSubtle
    radius: Theme.radius
    HoverHandler { id: hover; parent: tip.parent }
    Text {
        id: words
        anchors.centerIn: parent
        text: tip.text
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
}
