// SPDX-License-Identifier: GPL-3.0-or-later
//
// A choice among a few named values, drawn as a label between two arrows
// (the appliance has no drop-down toolkit; Tone Match uses buttons the same
// way). It shows the index it is given and reports a step; it keeps none.
import QtQuick
import Sonora

Row {
    id: st
    property var choices: []
    property int index: 0
    property bool enabledStepper: true
    property int labelWidth: 96
    signal chosen(int index)
    spacing: 0

    SButton {
        width: 24
        height: 24
        text: "<"
        available: st.enabledStepper
        onClicked: if (available) st.chosen((st.index + st.choices.length - 1) % st.choices.length)
    }
    Rectangle {
        width: st.labelWidth
        height: 24
        color: Theme.raised
        Text {
            anchors.centerIn: parent
            width: parent.width - 2 * Theme.space1
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: st.index >= 0 && st.index < st.choices.length ? st.choices[st.index] : "custom"
            color: st.enabledStepper ? Theme.text : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    SButton {
        width: 24
        height: 24
        text: ">"
        available: st.enabledStepper
        onClicked: if (available) st.chosen((st.index + 1) % st.choices.length)
    }
}
