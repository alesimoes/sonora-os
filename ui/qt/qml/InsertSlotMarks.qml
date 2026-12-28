// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel on its insert slot: a dot a section (filters, equaliser,
// compressor, gate; filled = in) and a 2 px gain-reduction bar along the
// bottom. No bar without a reading: an empty one would read as "no
// reduction".
import QtQuick
import Sonora

Item {
    id: marks
    required property var unit
    // Narrow strips keep the bar only.
    property bool dotted: true
    readonly property bool sounding: unit.active && !unit.bypass
    readonly property var lit: {
        const v = unit.values
        return [v.hpf_freq.position >= 0.0648 || v.lpf_freq.position <= 0.9342,
                v.eq_in.step === 1, v.comp_in.step === 1, v.gate_in.step === 1]
    }
    readonly property real dotsWidth: dotted ? 4 * 4 + 3 * 2 : 0

    Row {
        visible: marks.dotted
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        spacing: 2
        Repeater {
            model: 4
            Rectangle {
                required property int index
                objectName: "slotDot_" + index
                readonly property bool on: marks.sounding && marks.lit[index]
                width: 4; height: 4; radius: 2
                color: on ? Theme.accent : "transparent"
                border.color: on ? Theme.accent : Theme.textTertiary
            }
        }
    }
}
