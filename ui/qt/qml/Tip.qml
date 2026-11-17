// SPDX-License-Identifier: GPL-3.0-or-later
//
// A tooltip bubble under its parent. `shown` is a plain property, so a test
// forces it instead of waiting on a hover delay.
import QtQuick
import Sonora

Rectangle {
    id: tip
    property string text
    property bool shown: false
    visible: shown && text.length > 0
    z: 100
    x: Math.max(2 - parent.x, (parent.width - width) / 2)
    y: parent.height + Theme.space1
    width: label.implicitWidth + 2 * Theme.space2
    height: label.implicitHeight + Theme.space2
    radius: Theme.radius
    color: Theme.raised
    border.color: Theme.borderSubtle
    Text {
        id: label
        anchors.centerIn: parent
        text: tip.text
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
