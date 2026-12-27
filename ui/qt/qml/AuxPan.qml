// SPDX-License-Identifier: GPL-3.0-or-later
//
// The balance of an aux return, as a stereo track's (StripPan.qml): a bar
// filled from the centre, L and R marks, the value under it. Drag the bar
// (Ctrl for fine), Alt-click centres, the wheel moves it, a click on the
// value types one. It reads the strip (`aux`) and owns none of its state.
import QtQuick
import Sonora

Item {
    id: pan
    required property Item aux
    height: 30
    Rectangle {
        id: panTrack
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 8; radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.borderSubtle
        Rectangle {
            readonly property real c: panTrack.width / 2
            x: pan.aux.info.pan < 0 ? c + pan.aux.info.pan * c : c
            width: Math.max(2, Math.abs(pan.aux.info.pan) * c)
            height: parent.height
            radius: Theme.radiusSmall
            color: Theme.accent
        }
        Rectangle { x: panTrack.width / 2; width: 1; height: parent.height; color: Theme.textTertiary }
    }
    Rectangle { x: parent.width / 2; width: 2; height: 12; color: Theme.textSecondary }
    Text {
        anchors { left: parent.left; bottom: parent.bottom }
        text: "L"; color: Theme.textTertiary; font.pixelSize: Theme.textCaption
    }
    Text {
        anchors { right: parent.right; bottom: parent.bottom }
        text: "R"; color: Theme.textTertiary; font.pixelSize: Theme.textCaption
    }
    ValueField {
        id: panField
        objectName: "auxPanValue" + pan.aux.bus
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom }
        width: Math.min(parent.width, 44)
        height: 16
        shell: pan.aux.shell
        text: pan.aux.info.panText
        textColour: Theme.textSecondary
        fontPx: Theme.textCaption
        onSubmitted: (t) => { if (pan.aux.sends.setAuxPanText(pan.aux.bus, t)) panField.finish() }
    }
    MouseArea {
        objectName: "auxPan" + pan.aux.bus
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 14
        property real lastX: 0
        onPressed: (m) => {
            lastX = m.x
            if (m.modifiers & Qt.AltModifier) pan.aux.sends.resetAuxPan(pan.aux.bus)
        }
        onPositionChanged: (m) => {
            if (!pressed || (m.modifiers & Qt.AltModifier)) return
            pan.aux.sends.auxPanDrag(pan.aux.bus, m.x - lastX, width, (m.modifiers & Qt.ControlModifier) !== 0)
            lastX = m.x
        }
        // The wheel over the pan moves the pan and never the window.
        onWheel: (w) => {
            const dx = w.angleDelta.y / 120 * 4
            if (dx !== 0) pan.aux.sends.auxPanDrag(pan.aux.bus, dx, width, (w.modifiers & Qt.ControlModifier) !== 0)
        }
    }
}
