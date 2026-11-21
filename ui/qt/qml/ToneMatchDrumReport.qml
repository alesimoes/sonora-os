// SPDX-License-Identifier: GPL-3.0-or-later
//
// The report of the Tone Match Drum window (docs/design/tone-match-drum.md
// 2.4 and 4): the progress row with its phase and step (no ETA, no clock),
// the tier, one row per feature group with its verdict word, and the body
// pitch row, which without Voice reads RESIDUAL. It draws the view and
// decides nothing.
import QtQuick
import Sonora

Column {
    id: block
    required property var tm
    readonly property var v: tm.view
    spacing: Theme.space2
    objectName: "toneDrumReport"

    Item {  // progress: phase and step, never a time
        visible: block.v.showProgress
        width: parent.width
        height: visible ? 24 : 0
        Text {
            id: progressText
            objectName: "drumProgressText"
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.progressLabel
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
                width: parent.width * block.v.progressFraction
                height: parent.height
                radius: 4
                color: Theme.accent
            }
        }
    }

    Item {  // the tier is a word in an outline, never a verdict colour
        width: parent.width
        height: 20
        Text {
            id: tierLabel
            anchors.verticalCenter: parent.verticalCenter
            text: "FEATURES"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Rectangle {
            visible: block.v.tierText.length > 0
            objectName: "drumTierChip"
            anchors { left: tierLabel.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            width: Math.max(136, tierWord.implicitWidth + 2 * Theme.space2)
            height: 20
            radius: 4
            color: "transparent"
            border.width: 1
            border.color: Theme.borderStrong
            Text {
                id: tierWord
                anchors.centerIn: parent
                text: "TIER  " + block.v.tierText
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }

    Repeater {
        model: block.v.meters
        ToneMatchMeterRow {
            required property var modelData
            width: block.width
            meter: modelData
        }
    }
    ToneMatchMeterRow {  // the body pitch: what the stages cannot change
        visible: block.v.showPitch
        width: block.width
        meter: block.v.pitch
    }
}
