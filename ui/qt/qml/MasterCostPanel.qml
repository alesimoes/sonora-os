// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant's COST panel (docs/design/master-assistant-window.md 2.6):
// never folded, never behind a tab, so it has no collapse control. Before a
// proposal every chain figure is "-". The crest shows two numbers, and the
// first is red when the target asks for more than the limit allows.
import QtQuick
import Sonora

Column {
    id: panel
    required property var v
    spacing: 2

    Item {
        width: parent.width
        height: 20
        Text {
            text: "COST"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            anchors.right: parent.right
            text: "always visible"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }
    Repeater {
        model: panel.v.cost
        Row {
            required property var modelData
            required property int index
            objectName: "masterCost_" + index
            spacing: Theme.space2
            height: 16
            Text {
                width: modelData.readout.length > 0 ? 200 : implicitWidth
                text: modelData.label
                elide: Text.ElideRight
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                visible: modelData.readout.length > 0
                text: modelData.readout
                color: modelData.tone === "beyond" ? Theme.toneBeyond : Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
            MasterChip { word: modelData.chip; tone: modelData.tone; height: 16 }
        }
    }
    Text {
        objectName: "masterDynamicLine"
        visible: text.length > 0
        width: parent.width
        wrapMode: Text.Wrap
        text: panel.v.dynamicLine
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
