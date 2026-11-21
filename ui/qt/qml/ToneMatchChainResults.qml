// SPDX-License-Identifier: GPL-3.0-or-later
//
// The native chain search's results in the Tone Match window (ADR-0309,
// docs/design/tone-match.md 2.3 to 2.6): its progress, the five meters, the
// proposed chain as cards and the selected step's cells. Moved out of the
// window unchanged when the neural flow came (docs/design/tone-match-neural.md);
// it shows what ToneMatchController reports and keeps no state.
import QtQuick
import Sonora

Column {
    id: res
    required property var tm
    // Where a drop-down draws its list (an item that does not clip).
    property Item popupParent: null
    readonly property var v: tm.view
    spacing: Theme.space2

    Item {
        visible: res.v.showProgress
        width: parent.width
        height: visible ? 24 : 0
        Text {
            id: progressText
            objectName: "toneProgressText"
            anchors.verticalCenter: parent.verticalCenter
            text: res.v.progressText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Rectangle {
            anchors { left: progressText.right; right: parent.right; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2 }
            height: 8
            radius: 4
            color: Theme.sunken
            Rectangle {
                width: res.v.budget > 0 ? parent.width * res.v.evaluation / res.v.budget : 0
                height: parent.height
                radius: 4
                color: Theme.accent
            }
        }
    }
    Item {
        width: parent.width
        height: 20
        Text {
            text: "NATIVE CHAIN"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            objectName: "toneWithinCount"
            anchors.right: parent.right
            text: "WITHIN " + res.v.withinCount + " / 5"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold }
        }
    }
    Repeater {
        model: res.v.meters
        ToneMatchMeterRow {
            required property var modelData
            width: res.width
            meter: modelData
        }
    }
    Text {
        objectName: "toneChainTitle"
        text: res.v.chainTitle
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Flickable {
        width: parent.width
        height: res.v.cards.length > 0 ? 112 : 0
        contentWidth: cardRow.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Row {
            id: cardRow
            spacing: Theme.space2
            Repeater {
                model: res.v.cards
                ChainStepCard {
                    required property var modelData
                    step: modelData
                    selected: !modelData.ghost && modelData.step === res.tm.selectedStep
                    onClicked: res.tm.selectStep(modelData.step)
                }
            }
        }
    }
    Column {
        width: parent.width
        visible: res.tm.sections.length > 0
        Repeater {
            model: res.tm.sections
            InsertParamSection {
                width: res.width
                inserts: res.tm
                popupParent: res.popupParent
            }
        }
    }
}
