// SPDX-License-Identifier: GPL-3.0-or-later
//
// One row of the bus balance grid (docs/design/mix-balance-window.md 2.4,
// 2.5): name, a bar from -4 to +4 dB around the target with tolerance ticks,
// the hollow before marker and the filled now marker, the four figures and
// the verdict chip, then a note that names the limit when the band is not
// within. A band with no target at hand shows "-" and no chip, never a zero.
import QtQuick
import Sonora

Column {
    id: row
    required property var band
    readonly property color toneColour: band.tone === "within" ? Theme.toneWithin
                                        : band.tone === "close" ? Theme.toneClose
                                        : band.tone === "beyond" ? Theme.toneBeyond : Theme.borderStrong
    objectName: "mixBand_" + band.name
    spacing: 0

    Item {
        width: parent.width
        height: 20
        Text {
            id: nameText
            width: 88
            anchors.verticalCenter: parent.verticalCenter
            text: row.band.name
            elide: Text.ElideRight
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Row {
            id: figures
            anchors { right: chip.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            Repeater {
                model: [row.band.before, row.band.now, row.band.target, row.band.tol]
                Text {
                    required property var modelData
                    required property int index
                    width: 56
                    horizontalAlignment: Text.AlignRight
                    text: modelData
                    color: index === 1 ? Theme.text : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }
            }
        }
        Rectangle {
            id: bar
            anchors { left: nameText.right; right: figures.left; leftMargin: Theme.space2; rightMargin: Theme.space2
                      verticalCenter: parent.verticalCenter }
            height: 10
            radius: 3
            color: Theme.sunken
            border.width: 1
            border.color: Theme.borderSubtle
            Rectangle { x: parent.width / 2; width: 1; height: parent.height; color: Theme.textTertiary }
            Rectangle { x: parent.width * 0.25; width: 1; height: parent.height; color: Theme.text }
            Rectangle { x: parent.width * 0.75; width: 1; height: parent.height; color: Theme.text }
            Rectangle {  // before: hollow, a line
                visible: row.band.hasTarget
                x: parent.width * (0.5 + 0.5 * row.band.beforePos)
                width: 1
                height: parent.height
                color: Theme.textSecondary
            }
            Rectangle {  // now: filled with the verdict token
                visible: row.band.hasTarget
                x: parent.width * (0.5 + 0.5 * row.band.nowPos) - 2
                width: 4
                height: parent.height
                color: row.toneColour
            }
        }
        MixBalanceChip {
            id: chip
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            tone: row.band.tone
            label: row.band.chip
        }
    }
    Text {
        width: parent.width
        height: visible ? 16 : 0
        visible: row.band.note.length > 0
        text: row.band.note
        elide: Text.ElideRight
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
