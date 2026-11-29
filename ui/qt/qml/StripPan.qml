// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pan of a channel strip: a bar filled from the centre toward the side
// it leans, and its value under it. A stereo strip reads it as a balance:
// centre detent and L / R marks. Drag the bar sideways (Ctrl for fine),
// Alt-click centres, the wheel moves it, a click on the value types one.
// Extracted from ChannelStrip.qml; it reads the strip (`strip`) and owns
// none of its state.
import QtQuick
import Sonora

Item {
    id: pan
    required property Item strip
    // Where the pan is drawn a second time for the same track (the Edit
    // header), its parts are named with this in front, so each can be found.
    property string tag: ""
    function named(part) { return strip.isBus ? "" : (tag === "" ? part : tag + part.charAt(0).toUpperCase() + part.slice(1)) + strip.track }
    height: 30
    Rectangle {
        id: panTrack
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 8; radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.borderSubtle
        Rectangle {
            readonly property real c: panTrack.width / 2
            x: strip.shownPan < 0 ? c + strip.shownPan * c : c
            width: Math.max(2, Math.abs(strip.shownPan) * c)
            height: parent.height
            radius: Theme.radiusSmall
            color: Theme.accent
        }
        Rectangle { x: panTrack.width / 2; width: 1; height: parent.height; color: Theme.textTertiary }
    }
    Item {
        objectName: strip.stereo ? pan.named("balanceMarks") : ""
        visible: strip.stereo
        anchors.fill: parent
        Rectangle { x: parent.width / 2; width: 2; height: 12; color: Theme.textSecondary }
        Text {
            anchors { left: parent.left; bottom: parent.bottom }
            text: "L"; color: Theme.textTertiary; font.pixelSize: Theme.textCaption
        }
        Text {
            anchors { right: parent.right; bottom: parent.bottom }
            text: "R"; color: Theme.textTertiary; font.pixelSize: Theme.textCaption
        }
    }
    ValueField {
        id: panField
        objectName: pan.named("panValue")
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom }
        width: Math.min(parent.width, 44)
        height: 16
        shell: strip.shell
        text: strip.session.panText(strip.shownPan)
        textColour: Theme.textSecondary
        fontPx: Theme.textCaption
        editable: strip.mixer !== null
        onSubmitted: (t) => { if (strip.mixer.setPanText(strip.track, t)) panField.finish() }
    }
    MouseArea {
        objectName: pan.named("panArea")
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 14
        property real lastX: 0
        property bool holding: false
        onPressed: (m) => {
            lastX = m.x
            if (m.modifiers & Qt.AltModifier) {
                strip.session.resetPan(strip.track, m.modifiers)
            } else if (strip.mixer !== null) {
                holding = true
                strip.mixer.beginPan(strip.track, m.modifiers)
            }
        }
        function finish() {
            if (holding) strip.mixer.endPan(strip.track)
            holding = false
        }
        // The wheel over the pan moves the pan and never the window.
        onWheel: (w) => {
            const dx = w.angleDelta.y / 120 * 4
            if (dx === 0) return
            const fine = strip.session.fineAdjust(w.modifiers)
            if (strip.mixer !== null) {
                strip.mixer.wheelPan(strip.track, dx, width, fine, w.modifiers)
            } else {
                strip.session.panDrag(strip.track, dx, width, w.modifiers)
            }
        }
        onReleased: finish()
        onCanceled: finish()
        // A window closed mid-press delivers no onCanceled.
        Component.onDestruction: finish()
        onPositionChanged: (m) => {
            if (!pressed || (m.modifiers & Qt.AltModifier)) return
            if (strip.mixer !== null) {
                strip.mixer.panDrag(strip.track, m.x - lastX, width,
                                    strip.session.fineAdjust(m.modifiers), m.modifiers)
            } else {
                strip.session.panDrag(strip.track, m.x - lastX, width, m.modifiers)
            }
            lastX = m.x
        }
    }
}
