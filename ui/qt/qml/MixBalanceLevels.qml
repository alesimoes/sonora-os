// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fader moves Mix Balance proposes (ADR-0315, amendment 2026-12-27): one
// row per track, ticked to accept it, with the fader now, where it would go,
// and why. The rows and what is accepted are the model's.
import QtQuick
import Sonora

Column {
    id: levels
    required property var mb
    readonly property var v: mb.view
    spacing: Theme.space1
    objectName: "mixBalanceLevels"
    visible: v.levels.length > 0

    Text {
        text: "FADERS"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Repeater {
        model: levels.v.levels
        Rectangle {
            id: row
            required property var modelData
            objectName: "mixLevel_" + modelData.id
            width: levels.width
            height: 28
            radius: Theme.radiusSmall
            color: Theme.raised
            border.width: 1
            border.color: Theme.borderSubtle
            SButton {
                id: tick
                objectName: "mixLevelAccept_" + row.modelData.id
                anchors { left: parent.left; leftMargin: 2; verticalCenter: parent.verticalCenter }
                width: 64; height: 24
                text: row.modelData.accepted ? "Move" : "Leave"
                active: row.modelData.accepted
                available: levels.v.enabled.levels
                tip: "Move this fader when you press Apply, or leave it where it is"
                onClicked: if (available) levels.mb.acceptLevel(row.modelData.id, !row.modelData.accepted)
            }
            Text {
                id: name
                anchors { left: tick.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                width: 150
                text: row.modelData.name
                elide: Text.ElideRight
                color: row.modelData.accepted ? Theme.text : Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            Text {
                id: figures
                objectName: "mixLevelFigures_" + row.modelData.id
                anchors { left: name.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                width: 210
                text: row.modelData.from + " to " + row.modelData.to + "  (" + row.modelData.change + ")"
                color: row.modelData.accepted ? Theme.text : Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
            Text {
                anchors { left: figures.right; right: parent.right; leftMargin: Theme.space2; rightMargin: Theme.space2
                          verticalCenter: parent.verticalCenter }
                text: row.modelData.reason
                elide: Text.ElideRight
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }
}
