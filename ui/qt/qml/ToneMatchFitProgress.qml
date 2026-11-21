// SPDX-License-Identifier: GPL-3.0-or-later
//
// The progress of a neural fit (docs/design/tone-match-neural.md 4): the four
// phases, the step count, the ETA the trainer gave, and the native chain's and
// the neural model's scores side by side with the invariant that the lower is
// kept. The window holds no clock: the ETA text is the trainer's, relayed.
import QtQuick
import Sonora

Column {
    id: prog
    required property var nc
    readonly property var v: nc.view
    objectName: "toneFitProgress"
    visible: v.showProgress
    height: visible ? implicitHeight : 0
    spacing: Theme.space2

    Text {
        text: "FIT"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }

    Row {  // the stepper: current phase in text with an accent underline, done in secondary, pending in tertiary
        id: stepper
        width: parent.width
        height: 20
        Repeater {
            model: prog.v.phases
            Item {
                id: ph
                required property var modelData
                objectName: "toneFitPhase_" + modelData.key
                width: stepper.width / 4
                height: 20
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    elide: Text.ElideRight
                    text: ph.modelData.label
                    color: ph.modelData.state === "current" ? Theme.text
                         : ph.modelData.state === "done" ? Theme.textSecondary : Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall
                           weight: ph.modelData.state === "current" ? Font.DemiBold : Font.Normal }
                }
                Rectangle {
                    visible: ph.modelData.state === "current"
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; rightMargin: Theme.space2 }
                    height: 2
                    color: Theme.accent
                }
            }
        }
    }
    Text {
        objectName: "toneFitPhaseText"
        width: parent.width
        elide: Text.ElideRight
        text: prog.v.phaseText
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Rectangle {
        objectName: "toneFitBar"
        width: parent.width
        height: 8
        radius: 4
        color: Theme.sunken
        Rectangle {
            width: parent.width * prog.v.progress
            height: parent.height
            radius: 4
            color: Theme.accent
        }
    }
    Item {
        width: parent.width
        height: 16
        Text {
            objectName: "toneFitCount"
            text: prog.v.countText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Text {
            objectName: "toneFitEta"
            anchors.right: parent.right
            text: prog.v.etaText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Text {
        objectName: "toneFitEsr"
        visible: prog.v.bestEsrText.length > 0
        width: parent.width
        height: visible ? 16 : 0
        text: prog.v.bestEsrText
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
    }

    Row {  // the two scores side by side
        id: cards
        width: parent.width
        spacing: Theme.space3 + 0
        Repeater {
            model: [ { key: "baseline", card: prog.v.baselineCard, fill: Theme.textSecondary },
                     { key: "neural", card: prog.v.neuralCard, fill: Theme.accent } ]
            Rectangle {
                id: card
                required property var modelData
                objectName: "toneFitCard_" + modelData.key
                width: (cards.width - cards.spacing) / 2
                height: 56
                radius: Theme.radius
                color: Theme.raised
                border.color: Theme.borderSubtle
                Text {
                    x: Theme.space2; y: Theme.space1
                    text: card.modelData.card.title
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                }
                Text {
                    objectName: "toneFitScore_" + card.modelData.key
                    anchors { right: parent.right; top: parent.top; rightMargin: Theme.space2; topMargin: Theme.space1 }
                    text: card.modelData.card.score
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } }
                }
                Rectangle {
                    x: Theme.space2
                    y: 26
                    width: parent.width - 2 * Theme.space2
                    height: 8
                    radius: 4
                    color: Theme.sunken
                    Rectangle {
                        width: parent.width * card.modelData.card.fill
                        height: parent.height
                        radius: 4
                        color: card.modelData.fill
                    }
                }
                Text {
                    objectName: "toneFitNote_" + card.modelData.key
                    x: Theme.space2
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: Theme.space1
                    width: parent.width - 2 * Theme.space2
                    elide: Text.ElideRight
                    text: card.modelData.card.note
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
        }
    }
    Text {
        objectName: "toneFitNeverWorse"
        width: parent.width
        wrapMode: Text.Wrap
        text: prog.v.neverWorse
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
