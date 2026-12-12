// SPDX-License-Identifier: GPL-3.0-or-later
//
// A strip filter's frequency knob (ADR-0371): drag up or down (Ctrl for
// fine), Alt-click to return to the default. The taper is
// TrackFilterModel's, so a pixel moves the same fraction of an octave
// anywhere on the range. Each step applies one SetMix; the engine glides.
import QtQuick
import Sonora

Item {
    id: knob
    required property var filters
    required property int track
    required property bool high
    property real hz: 80
    property bool lit: false
    readonly property real norm: filters === null ? 0 : filters.norm(high, hz)
    // Degrees either side of straight up, as a console's pot turns.
    readonly property real sweep: 135

    implicitWidth: 22
    implicitHeight: 22

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: Theme.sunken
        border { width: 1; color: knob.lit ? Theme.accent : Theme.borderSubtle }
    }
    Rectangle {
        id: pointer
        width: 2
        height: knob.height / 2 - 3
        radius: 1
        x: knob.width / 2 - 1
        y: 3
        color: knob.lit ? Theme.accent : Theme.textSecondary
        transform: Rotation {
            origin.x: 1
            origin.y: pointer.height + 0
            angle: -knob.sweep + 2 * knob.sweep * knob.norm
        }
    }

    MouseArea {
        id: drag
        anchors.fill: parent
        property real lastY: 0
        property real startNorm: 0
        onPressed: (mouse) => {
            if ((mouse.modifiers & Qt.AltModifier) !== 0) {
                knob.filters.resetHz(knob.track, knob.high);
                mouse.accepted = true;
                return;
            }
            lastY = mouse.y;
            startNorm = knob.norm;
        }
        onPositionChanged: (mouse) => {
            if (!pressed || (mouse.modifiers & Qt.AltModifier) !== 0) return;
            const fine = (mouse.modifiers & Qt.ControlModifier) !== 0;
            const step = (lastY - mouse.y) / (fine ? 1200 : 120);
            lastY = mouse.y;
            startNorm = Math.max(0, Math.min(1, startNorm + step));
            knob.filters.setHz(knob.track, knob.high, knob.filters.hzAt(knob.high, startNorm));
        }
    }
}
