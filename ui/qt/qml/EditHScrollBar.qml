// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bar under the Edit timeline (ADR-0300): where the view sits in the
// session, in frames, so it follows zoom. Dragging the thumb scrolls, a click
// on the track beside it pages by one view, and it hides when the whole
// session fits. It looks and acts like the Mix window's StripScrollBar; the
// thumb maths are its own because this one reads frames, not a Flickable.
import QtQuick
import Sonora

Item {
    id: bar
    objectName: "editHScrollBar"
    required property SessionModel session
    readonly property real viewStart: session.viewStartFrames
    readonly property real viewSpan: session.viewSpanFrames
    readonly property real content: session.viewContentFrames
    readonly property real maxStart: Math.max(0, content - viewSpan)
    readonly property real trackSize: width
    readonly property real thumbSize: content > 0
        ? Math.min(trackSize, Math.max(24, trackSize * viewSpan / content)) : trackSize
    readonly property real room: Math.max(1, trackSize - thumbSize)
    readonly property real slim: 6
    readonly property real fat: 8
    readonly property bool hot: hover.hovered || thumbArea.pressed
    readonly property real drawn: hot ? fat : slim
    height: 14
    // Shown or not is state kept by a handler, not a binding on viewSpan and
    // content: hiding the bar moves the lanes' bottom edge, which resizes the
    // scene, which sets the viewport and re-notifies viewSpan and content
    // while the binding is still being evaluated (a binding loop).
    property bool needed: false
    visible: needed
    function refresh() {
        const span = session.viewSpanFrames, whole = session.viewContentFrames
        needed = span > 0 && whole > span + 0.5
    }
    Component.onCompleted: refresh()
    Connections {
        target: bar.session
        function onHscrollChanged() { bar.refresh() }
    }
    HoverHandler { id: hover }

    function moveTo(frame) {
        session.scrollToFrame(Math.max(0, Math.min(maxStart, frame)))
    }

    Rectangle {
        objectName: "editHScrollTrack"
        x: 0
        y: parent.height - bar.drawn
        width: parent.width
        height: bar.drawn
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.borderSubtle
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        onPressed: (m) => {
            if (m.x < thumb.x) bar.moveTo(bar.viewStart - bar.viewSpan)
            else if (m.x > thumb.x + bar.thumbSize) bar.moveTo(bar.viewStart + bar.viewSpan)
        }
    }
    Rectangle {
        id: thumb
        objectName: "editHScrollThumb"
        x: bar.maxStart > 0 ? Math.min(bar.viewStart, bar.maxStart) / bar.maxStart * bar.room : 0
        y: parent.height - bar.drawn + 1
        width: bar.thumbSize
        height: bar.drawn - 2
        radius: Theme.radiusSmall
        color: thumbArea.pressed || thumbArea.containsMouse ? Theme.textSecondary : Theme.textTertiary
        MouseArea {
            id: thumbArea
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            hoverEnabled: true
            property real grab: 0
            property real startFrame: 0
            onPressed: (m) => {
                grab = mapToItem(bar, m.x, m.y).x
                startFrame = bar.viewStart
            }
            onPositionChanged: (m) => {
                if (!pressed) return
                const d = mapToItem(bar, m.x, m.y).x - grab
                bar.moveTo(startFrame + d * bar.maxStart / bar.room)
            }
        }
    }
}
