// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chord follow choice for a MIDI region: Off, Transpose from reference chord,
// Snap to chord tones. Reports the mode; ChordTrackModel::apply_follow does it.
import QtQuick
import QtQuick.Controls
import Sonora

Menu {
    id: menu
    // "off", "transpose" or "snap": what the region does now.
    property string mode: "off"
    signal modeChosen(string mode)

    Repeater {
        model: [
            { key: "off", label: qsTr("Off") },
            { key: "transpose", label: qsTr("Transpose from reference chord") },
            { key: "snap", label: qsTr("Snap to chord tones") }
        ]
        delegate: MenuItem {
            required property var modelData
            text: modelData.label
            checkable: true
            checked: menu.mode === modelData.key
            onTriggered: menu.modeChosen(modelData.key)
        }
    }
}
