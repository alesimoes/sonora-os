// SPDX-License-Identifier: GPL-3.0-or-later
//
// One metric row (docs/design/mix-balance-window.md 2.4): masking, band
// dynamics, crest, loudness. The bar fills to distance / (2 x tolerance); the
// chip carries its word; a metric the report lacks reads "not measured".
import QtQuick
import Sonora

Column {
    id: row
    required property var metric
    readonly property color toneColour: metric.tone === "within" ? Theme.toneWithin
                                        : metric.tone === "close" ? Theme.toneClose
                                        : metric.tone === "beyond" ? Theme.toneBeyond : Theme.borderStrong
    objectName: "mixMetric_" + metric.name
    spacing: 0

    Item {
        width: parent.width
        height: 24
        Text {
            id: nameText
            width: 104
            anchors.verticalCenter: parent.verticalCenter
            text: row.metric.name
            elide: Text.ElideRight
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Text {
            id: readout
            anchors { right: chip.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            width: 168
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
            text: row.metric.readout + (row.metric.limit.length > 0 && row.metric.tone !== "none"
                                        ? "  (" + row.metric.limit + ")" : "")
            color: row.metric.tone === "none" ? Theme.textSecondary : Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Rectangle {
            anchors { left: nameText.right; right: readout.left; leftMargin: Theme.space2; rightMargin: Theme.space2
                      verticalCenter: parent.verticalCenter }
            height: 10
            radius: 3
            color: Theme.sunken
            border.width: 1
            border.color: Theme.borderSubtle
            Rectangle {
                width: (parent.width - 2) * row.metric.fill
                x: 1
                height: parent.height - 2
                y: 1
                radius: 2
                color: row.toneColour
            }
            Rectangle { x: parent.width / 2; width: 1; height: parent.height; color: Theme.text }
        }
        MixBalanceChip {
            id: chip
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            tone: row.metric.tone
            label: row.metric.chip
        }
    }
    Text {
        width: parent.width
        height: visible ? 16 : 0
        visible: row.metric.note.length > 0
        text: row.metric.note
        elide: Text.ElideRight
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
