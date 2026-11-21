// SPDX-License-Identifier: GPL-3.0-or-later
//
// One of the four chain cards (docs/design/master-assistant-window.md 2.7), 176 x 128: a
// summary of the step, four readout rows. A step the proposal does not hold is
// a "Not needed" card with its reason. Click selects it and its parameters open
// below as the Insert panel's cells. A ghosted card is a report only.
import QtQuick
import Sonora

Rectangle {
    id: card
    required property var step
    property bool selected: false
    signal clicked()
    objectName: step.pruned ? "masterCard_pruned_" + step.role : "masterCard_" + step.step

    width: 176
    height: 128
    radius: 4
    color: step.pruned ? "transparent" : Theme.raised
    border.width: 1
    border.color: selected ? Theme.accent : (step.pruned ? Theme.borderStrong : Theme.borderSubtle)
    opacity: step.ghosted ? 0.45 : 1.0

    Text {
        x: Theme.space2; y: Theme.space1
        width: parent.width - 2 * Theme.space2
        height: 16
        text: card.step.role
        color: Theme.textSecondary
        elide: Text.ElideRight
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        x: Theme.space2; y: 20
        width: parent.width - 2 * Theme.space2
        height: 20
        text: card.step.name
        color: card.step.pruned ? Theme.textSecondary : Theme.text
        elide: Text.ElideRight
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    Text {
        visible: card.step.pruned
        x: Theme.space2; y: 44
        width: parent.width - 2 * Theme.space2
        wrapMode: Text.Wrap
        text: card.step.prunedText
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Column {
        visible: !card.step.pruned
        x: Theme.space2; y: 44
        width: parent.width - 2 * Theme.space2
        Repeater {
            model: card.step.lines
            Text {
                required property string modelData
                width: parent.width
                height: 16
                text: modelData
                elide: Text.ElideRight
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
        }
    }
    Rectangle {  // the edited dot: a value changed after the proposal
        visible: card.step.edited
        width: 6; height: 6; radius: 3
        anchors { right: parent.right; top: parent.top; margins: Theme.space1 }
        color: Theme.caution
    }
    MouseArea {
        anchors.fill: parent
        enabled: !card.step.pruned
        onClicked: card.clicked()
    }
}
