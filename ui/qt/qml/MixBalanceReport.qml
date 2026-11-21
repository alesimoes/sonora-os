// SPDX-License-Identifier: GPL-3.0-or-later
//
// The balance report of the Mix Balance window (docs/design/mix-balance-window.md
// 2.4, 2.7): eight bus bands with before, now, target, tolerance and a verdict
// chip, the four metrics, and the masking pairs with "leader kept". It draws
// the controller's view; every figure and word is the model's.
import QtQuick
import Sonora

Column {
    id: report
    required property var mb
    readonly property var v: mb.view
    spacing: Theme.space2
    objectName: "mixBalanceReport"
    visible: v.hasReport

    Item {
        width: parent.width
        height: 16
        Text {
            id: head
            objectName: "mixBandHead"
            anchors.verticalCenter: parent.verticalCenter
            text: report.v.bandHead
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
            MouseArea { id: headArea; anchors.fill: parent; hoverEnabled: true }
            Tip { text: "Tilt removed: the mean of the eight bands is taken out of every value."; shown: headArea.containsMouse }
        }
        Row {
            anchors { right: parent.right; rightMargin: 96 + Theme.space2; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            Repeater {
                model: ["Before", "Now", "Target", "Tol"]
                Text {
                    required property var modelData
                    width: 56
                    horizontalAlignment: Text.AlignRight
                    text: modelData
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
        }
    }
    Column {
        width: parent.width
        Repeater {
            model: report.v.bands
            MixBalanceBandRow {
                required property var modelData
                width: report.width
                band: modelData
            }
        }
    }
    Column {
        width: parent.width
        spacing: Theme.space1
        Repeater {
            model: report.v.metrics
            MixBalanceMetricRow {
                required property var modelData
                width: report.width
                metric: modelData
            }
        }
    }

    Item {
        width: parent.width
        height: 20
        Text {
            objectName: "mixPairsTitle"
            anchors.verticalCenter: parent.verticalCenter
            text: report.v.pairsTitle
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        SButton {
            objectName: "mixShowAllPairs"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            visible: report.v.pairsMore
            width: 72; height: 20
            text: "Show all"
            fontPx: Theme.textCaption; bold: false
            onClicked: report.mb.setPairsAll(true)
        }
    }
    Column {
        width: parent.width
        Repeater {
            model: report.v.pairs
            Item {
                required property var modelData
                width: report.width
                height: 24
                Text {
                    id: names
                    width: 200
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.names
                    elide: Text.ElideRight
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Text {
                    id: band
                    anchors { left: names.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    width: 88
                    text: modelData.band
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }
                Text {
                    id: contested
                    anchors { left: band.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    width: 112
                    text: modelData.contested
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }
                MixBalanceChip {
                    id: pairChip
                    anchors { left: contested.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    width: 72
                    tone: modelData.tone
                    label: modelData.word
                }
                Text {
                    visible: modelData.leaderKept
                    anchors { left: pairChip.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: "leader kept"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
        }
    }
}
