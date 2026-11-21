// SPDX-License-Identifier: GPL-3.0-or-later
//
// The proposal of the Mix Balance window (docs/design/mix-balance-window.md
// 2.8, 2.9): the hard-limit chips, then a card per strip, bus first. A step is
// a ChainStepCard summary and the Insert panel's own cells (ADR-0304); a value
// that is edited clamps at its limit. When no multiband is proposed the card
// says so in one line and draws no placeholder. Cards past the eighth start
// folded; the fold state is the model's.
import QtQuick
import Sonora

Column {
    id: cards
    required property var mb
    property Item popupParent: null
    readonly property var v: mb.view
    spacing: Theme.space2
    objectName: "mixBalanceCards"
    visible: v.hasReport

    Text {
        objectName: "mixProposalTitle"
        text: cards.v.proposalTitle
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Flow {
        width: parent.width
        spacing: Theme.space2
        Repeater {
            model: cards.v.limits
            Rectangle {
                required property var modelData
                objectName: "mixLimit_" + modelData.name
                width: Math.max(120, (cards.width - 3 * Theme.space2) / 4)
                height: 24
                radius: Theme.radiusSmall
                color: Theme.raised
                border.width: 1
                border.color: modelData.atLimit ? Theme.caution : Theme.borderSubtle
                Text {
                    anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter
                              verticalCenterOffset: -2 }
                    text: modelData.name + "  " + modelData.used
                    color: modelData.atLimit ? Theme.caution : Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }
                Rectangle {  // used / limit
                    anchors { left: parent.left; bottom: parent.bottom; margins: 1 }
                    height: 4
                    width: (parent.width - 2) * modelData.fraction
                    color: modelData.atLimit ? Theme.caution : Theme.text
                }
            }
        }
    }
    Text {
        visible: cards.v.cards.length === 0 && cards.v.hasReport
        text: "No insert is proposed."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Repeater {
        model: cards.v.cards
        Rectangle {
            id: card
            required property var modelData
            width: cards.width
            height: body.implicitHeight + 2 * 1
            radius: 4
            color: Theme.raised
            border.width: 1
            border.color: modelData.caution ? Theme.caution : Theme.borderSubtle
            objectName: "mixCard_" + modelData.key

            Column {
                id: body
                x: 1; y: 1
                width: parent.width - 2
                Item {  // header, 24 px
                    width: parent.width
                    height: 24
                    Text {
                        id: label
                        x: Theme.space2
                        anchors.verticalCenter: parent.verticalCenter
                        text: card.modelData.label.toUpperCase()
                        color: card.modelData.caution ? Theme.caution : Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
                    }
                    Text {
                        anchors { left: label.right; right: steps.left; leftMargin: Theme.space2; rightMargin: Theme.space2
                                  verticalCenter: parent.verticalCenter }
                        text: card.modelData.name
                        elide: Text.ElideRight
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    Text {
                        id: steps
                        anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                        text: card.modelData.stepsText + (card.modelData.folded ? "  +" : "  -")
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    MouseArea {
                        objectName: "mixCardFold_" + card.modelData.key
                        anchors.fill: parent
                        onClicked: cards.mb.setFolded(card.modelData.key, !card.modelData.folded)
                    }
                }
                Column {
                    visible: !card.modelData.folded
                    width: parent.width
                    spacing: Theme.space1
                    Repeater {
                        model: card.modelData.steps
                        Column {
                            required property var modelData
                            width: card.width - 2 * Theme.space2
                            x: Theme.space2
                            spacing: Theme.space1
                            Row {
                                spacing: Theme.space2
                                ChainStepCard {
                                    step: modelData
                                    width: 136
                                }
                                Text {
                                    width: parent.parent.width - 136 - Theme.space2
                                    anchors.verticalCenter: parent.verticalCenter
                                    wrapMode: Text.Wrap
                                    text: modelData.reason
                                    color: Theme.textSecondary
                                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                                }
                            }
                            Repeater {
                                model: modelData.sections
                                InsertParamSection {
                                    width: parent.width
                                    inserts: cards.mb
                                    popupParent: cards.popupParent
                                }
                            }
                        }
                    }
                    Text {
                        visible: card.modelData.notProposed.length > 0
                        x: Theme.space2
                        width: parent.width - 2 * Theme.space2
                        height: visible ? implicitHeight + Theme.space1 : 0
                        wrapMode: Text.Wrap
                        text: card.modelData.notProposed
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
            }
        }
    }
}
