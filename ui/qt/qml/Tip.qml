// SPDX-License-Identifier: GPL-3.0-or-later
//
// A tooltip bubble under its parent. `shown` is a plain property, so a test
// forces it instead of waiting on a hover delay; `delay` is opt-in, for rows
// of small buttons where a bubble at every pass of the pointer would be noise.
import QtQuick
import Sonora

Rectangle {
    id: tip
    property string text
    property bool shown: false
    // Shown only after the pointer has rested this long (ms). 0: at once.
    property int delay: 0
    property bool rested: false
    onShownChanged: {
        rested = false
        if (shown && delay > 0) rest.restart(); else rest.stop()
    }
    Timer { id: rest; interval: tip.delay; onTriggered: tip.rested = true }
    visible: shown && text.length > 0 && (delay <= 0 || rested)
    z: 100
    // Centred under the parent, but never past the window's right edge (a
    // button at the edge of a side panel) nor past the left of its row. Read
    // when it shows: mapToItem does not follow a later move.
    x: {
        const centred = Math.max(2 - parent.x, (parent.width - width) / 2)
        const room = shown && tip.Window.window !== null ? tip.Window.width : 0
        if (room <= 0) return centred
        return Math.min(centred, room - 2 - width - parent.mapToItem(null, 0, 0).x)
    }
    // A long explanation wraps at a readable width instead of running across
    // the window; it drops below its parent, or goes above when the window
    // has no room under it, so it never leaves the screen.
    readonly property real maxLabel: 260
    y: {
        const below = parent.height + Theme.space1
        if (!shown || tip.Window.window === null) return below
        const top = parent.mapToItem(null, 0, 0).y
        const need = height * tip.scale
        return top + parent.height + need + 4 > tip.Window.height && top - need - 4 > 0 ? -height - Theme.space1 : below
    }
    width: Math.min(measure.implicitWidth, maxLabel) + 2 * Theme.space2
    height: label.implicitHeight + Theme.space2
    radius: Theme.radius
    color: Theme.raised
    border.color: Theme.borderSubtle
    Text {
        id: measure
        visible: false
        text: tip.text
        font: label.font
    }
    Text {
        id: label
        anchors.centerIn: parent
        width: Math.min(measure.implicitWidth, tip.maxLabel)
        wrapMode: Text.Wrap
        text: tip.text
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
