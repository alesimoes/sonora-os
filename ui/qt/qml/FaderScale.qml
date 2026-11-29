// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dB marks of a channel strip's fader, at the taper's own positions
// (fader_taper.h, asked through SessionModel): a number at the strip's left
// edge and a tick at the slot. The ticks tie the numbers to the fader, so
// they are not read as the meter's scale that stands a few pixels away, and
// unity (0 dB) is the heavy mark, the one the hand looks for. Extracted from
// ChannelStrip.qml; it reads the strip (`strip`), it owns none of its state.
import QtQuick
import Sonora

Item {
    id: marks
    required property Item strip
    // The fader zone's cap height and travel, and where its slot is.
    required property real capH
    required property real travel
    required property real slotX

    Repeater {
        model: marks.strip.width >= 56 ? [12, 6, 0, -5, -10, -20, -30, -40, -60] : [12, 0, -10, -30, -60]
        Item {
            id: mark
            required property int modelData
            readonly property bool unity: modelData === 0
            y: marks.capH / 2 + (1 - marks.strip.session.faderPosition(modelData)) * marks.travel
            Text {
                x: 2
                y: -height / 2
                text: mark.modelData > 0 ? "+" + mark.modelData : mark.modelData
                color: mark.unity ? Theme.text
                                  : marks.strip.selected ? Theme.textSecondary : Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 }
                       weight: mark.unity ? Font.DemiBold : Font.Normal }
            }
            Rectangle {
                objectName: mark.unity ? "faderUnityTick" : ""
                x: marks.slotX - width - 3
                y: -0.5
                width: mark.unity ? 8 : 4
                height: 1
                color: mark.unity ? Theme.textSecondary : Theme.borderStrong
            }
        }
    }
}
