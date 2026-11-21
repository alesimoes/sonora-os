// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip of the clean hits of the region (docs/design/tone-match-drum.md
// 2.3 and 7.2): one chip per clean hit with a checkbox that excludes it from
// the average, its time from the region's start and a play glyph. A click on
// a chip's checkbox excludes; the glyph plays. Without a hit extractor in the
// build there is no strip and the line says so, rather than showing none.
import QtQuick
import Sonora

Column {
    id: block
    required property var tm
    readonly property var v: tm.view
    readonly property var en: v.enabled
    readonly property var chips: v.hits.filter(h => h.chip)
    spacing: Theme.space1
    objectName: "toneDrumHits"

    Item {
        width: parent.width
        height: 24
        visible: block.v.hitsAvailable && block.chips.length > 0
        Text {
            id: hitsLabel
            anchors.verticalCenter: parent.verticalCenter
            text: "HITS"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            id: countText
            objectName: "drumHitCount"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: block.v.hitCountText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Flickable {  // under 728 px the row scrolls sideways
            anchors { left: hitsLabel.right; right: countText.left; leftMargin: Theme.space2; rightMargin: Theme.space2
                      verticalCenter: parent.verticalCenter }
            height: 24
            contentWidth: chipRow.width
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Row {
                id: chipRow
                spacing: Theme.space2
                Repeater {
                    model: block.chips
                    Rectangle {
                        id: chip
                        required property var modelData
                        required property int index
                        objectName: "drumHitChip_" + modelData.index
                        width: 84
                        height: 24
                        radius: Theme.radiusSmall
                        color: modelData.playing ? Theme.accent : Theme.raised
                        border.width: 1
                        border.color: activeFocus ? Theme.accent : Theme.borderSubtle
                        activeFocusOnTab: true
                        opacity: modelData.used ? 1.0 : 0.6
                        Keys.onSpacePressed: block.tm.playHit(index)
                        Keys.onReturnPressed: if (block.en.hits) block.tm.toggleHit(index)
                        Keys.onLeftPressed: nextItemInFocusChain(false).forceActiveFocus()
                        Keys.onRightPressed: nextItemInFocusChain(true).forceActiveFocus()
                        Rectangle {  // the checkbox: used or excluded
                            id: box
                            objectName: "drumHitBox_" + chip.modelData.index
                            x: 4; anchors.verticalCenter: parent.verticalCenter
                            width: 16; height: 16; radius: 2
                            color: chip.modelData.used ? Theme.accent : "transparent"
                            border.width: 1
                            border.color: Theme.borderStrong
                            MouseArea {
                                anchors { fill: parent; margins: -4 }
                                enabled: block.en.hits
                                onClicked: block.tm.toggleHit(chip.index)
                            }
                        }
                        Text {
                            anchors { left: box.right; right: play.left; verticalCenter: parent.verticalCenter
                                      leftMargin: 4 }
                            text: chip.modelData.label
                            elide: Text.ElideRight
                            color: chip.modelData.playing ? Theme.textOnAccent : Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                        }
                        Text {  // play: off, with the reason, when the build cannot play a hit
                            id: play
                            objectName: "drumHitPlay_" + chip.modelData.index
                            anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                            width: 16
                            horizontalAlignment: Text.AlignHCenter
                            text: "▶"
                            color: block.v.hitPreviewAvailable ? (chip.modelData.playing ? Theme.textOnAccent : Theme.accent)
                                                              : Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                            MouseArea {
                                anchors { fill: parent; margins: -4 }
                                onClicked: block.tm.playHit(chip.index)
                            }
                        }
                    }
                }
            }
        }
    }
    Text {  // why there is no strip, when there is none
        objectName: "drumHitsNote"
        width: parent.width
        visible: !block.v.hitsAvailable
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: block.v.hitsNote
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
