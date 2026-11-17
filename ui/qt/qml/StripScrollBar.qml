// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bar under the Mix window's strips: a track and a thumb that are a
// control, not a picture. Dragging the thumb moves the strips, a click on
// the track beside it pages by one view, and the thumb never shrinks below
// a size a pointer can find. Vertical too, for a window shorter than a strip.
import QtQuick
import Sonora

Item {
    id: bar
    property Flickable flick: null
    property bool vertical: false
    readonly property real viewSize: vertical ? flick.height : flick.width
    readonly property real contentSize: vertical ? flick.contentHeight : flick.contentWidth
    readonly property real position: vertical ? flick.contentY : flick.contentX
    readonly property real maxPosition: Math.max(0, contentSize - viewSize)
    readonly property real trackSize: vertical ? height : width
    readonly property real thumbSize: contentSize > 0
        ? Math.min(trackSize, Math.max(24, trackSize * viewSize / contentSize)) : trackSize
    readonly property real room: Math.max(1, trackSize - thumbSize)
    visible: contentSize > viewSize + 0.5

    function moveTo(p) {
        const v = Math.max(0, Math.min(maxPosition, p))
        if (vertical) flick.contentY = v
        else flick.contentX = v
    }

    Rectangle {
        objectName: "stripsScrollTrack"
        anchors.fill: parent
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.borderSubtle
    }
    MouseArea {
        anchors.fill: parent
        onPressed: (m) => {
            const at = bar.vertical ? m.y : m.x
            const start = thumb.pos
            if (at < start) bar.moveTo(bar.position - bar.viewSize)
            else if (at > start + bar.thumbSize) bar.moveTo(bar.position + bar.viewSize)
        }
    }
    Rectangle {
        id: thumb
        objectName: bar.vertical ? "stripsScrollBarV" : "stripsScrollBar"
        readonly property real pos: bar.maxPosition > 0 ? bar.position / bar.maxPosition * bar.room : 0
        x: bar.vertical ? 1 : pos
        y: bar.vertical ? pos : 1
        width: bar.vertical ? parent.width - 2 : bar.thumbSize
        height: bar.vertical ? bar.thumbSize : parent.height - 2
        radius: Theme.radiusSmall
        color: thumbArea.pressed || thumbArea.containsMouse ? Theme.textSecondary : Theme.textTertiary
        MouseArea {
            id: thumbArea
            anchors.fill: parent
            hoverEnabled: true
            property real grab: 0
            property real startPos: 0
            onPressed: (m) => {
                const p = mapToItem(bar, m.x, m.y)
                grab = bar.vertical ? p.y : p.x
                startPos = bar.position
            }
            onPositionChanged: (m) => {
                if (!pressed) return
                const p = mapToItem(bar, m.x, m.y)
                const d = (bar.vertical ? p.y : p.x) - grab
                bar.moveTo(startPos + d * bar.maxPosition / bar.room)
            }
        }
    }
}
