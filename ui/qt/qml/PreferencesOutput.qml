// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Preferences > Play through: the outputs' device, apart from the one
// recorded from (ADR-0248, amendment of 2026-12-27). A pick is in use at once;
// the line under it says what plays now, in the caution colour while the
// chosen device is away. `output` is the audioOutput model or null.
import QtQuick
import Sonora

Column {
    id: block
    property var output: null
    // Where the list is drawn: the window, which does not clip it.
    property Item popupParent: null
    spacing: Theme.space1
    visible: output !== null && output.available

    Text {
        text: "PLAY THROUGH"
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }
    ChoiceDropDown {
        objectName: "prefAudioOutput"
        width: parent.width
        key: "audioOutput"
        popupParent: block.popupParent
        wheelSteps: false
        altResets: false
        labels: block.output ? block.output.choices : []
        current: block.output ? block.output.chosenIndex : -1
        onPicked: (index) => block.output.pick(index)
        // A list left open must not be there when the window returns.
        onVisibleChanged: if (!visible) open = false
    }
    Text {
        objectName: "prefAudioOutputState"
        width: parent.width
        wrapMode: Text.Wrap
        text: block.output ? block.output.stateText : ""
        color: block.output && block.output.waiting ? Theme.caution : Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        objectName: "prefAudioOutputRefusal"
        width: parent.width
        wrapMode: Text.Wrap
        visible: text.length > 0
        text: block.output ? block.output.refusal : ""
        color: Theme.alarm
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
}
