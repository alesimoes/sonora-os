// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum flow in the window (docs/design/tone-match-drum.md):
// what the run is given (the mix and good-enough choices), its progress, the
// measured tier, the eight-family meters, the strips of hits the analyzer
// used or left out and why, and the native chain with its cells. It draws
// what ToneMatchDrumController reports and keeps no state: every sentence and
// every enabled flag is the model's. Only what the baseline engine does is
// here; Shape, Timbre, Voice, Exact capture and hit exclusion are absent
// because their engines do not exist, and a control for them would lie.
import QtQuick
import Sonora

Column {
    id: blk
    required property var dc
    property Item popupParent: null
    readonly property var v: dc.view
    readonly property var en: v.enabled
    objectName: "toneDrumBlock"
    spacing: Theme.space2

    Text {
        objectName: "toneDrumTitle"
        text: blk.v.title.toUpperCase()
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Row {
        spacing: Theme.space2
        SButton {
            objectName: "toneDrumMix"
            height: 28
            width: 128
            text: blk.v.forceMix ? "[x] This is a mix" : "[ ] This is a mix"
            available: blk.en.mixToggle
            tip: "Say the reference is a mixed song; otherwise the analyzer decides."
            onClicked: if (available) blk.dc.setForceMix(!blk.v.forceMix)
        }
        SButton {
            objectName: "toneDrumGoodEnough"
            height: 28
            width: 176
            text: blk.v.goodEnough ? "[x] Stop when good enough" : "[ ] Stop when good enough"
            available: blk.en.goodEnough
            onClicked: if (available) blk.dc.setGoodEnough(!blk.v.goodEnough)
        }
        Text {
            objectName: "toneDrumMode"
            anchors.verticalCenter: parent.verticalCenter
            text: blk.v.modeText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Text {
        objectName: "toneDrumIsolationNote"
        visible: text.length > 0
        height: visible ? implicitHeight : 0
        width: parent.width
        wrapMode: Text.Wrap
        text: blk.v.isolationNote
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Item {
        visible: blk.v.showProgress
        width: parent.width
        height: visible ? 24 : 0
        Text {
            id: progressText
            objectName: "toneDrumProgress"
            anchors.verticalCenter: parent.verticalCenter
            text: blk.v.progressText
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
                width: blk.v.budget > 0 ? parent.width * blk.v.evaluation / blk.v.budget : 0
                height: parent.height
                radius: 4
                color: Theme.accent
            }
        }
    }

    Item {
        width: parent.width
        height: 28
        Text {
            id: head
            anchors.verticalCenter: parent.verticalCenter
            text: "DRUM FEATURES"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        ToneMatchTierBadge {
            objectName: "toneDrumBadge"
            visible: blk.v.showBadge
            anchors { left: head.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.space2 }
            badge: blk.v.badge
        }
        Text {
            objectName: "toneDrumWithin"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: "WITHIN " + blk.v.withinCount + " / " + blk.v.meterCount
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold }
        }
    }
    Repeater {
        model: blk.v.meters
        ToneMatchMeterRow {
            required property var modelData
            width: blk.width
            meter: modelData
        }
    }
    Text {
        objectName: "toneDrumBodyPitch"
        visible: text.length > 0
        height: visible ? implicitHeight : 0
        width: parent.width
        wrapMode: Text.Wrap
        text: blk.v.bodyPitchNote
        color: Theme.textSecondary  // a residual the chain cannot reach, never a verdict
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Repeater {
        model: blk.v.tierNotes
        Text {
            required property string modelData
            width: blk.width
            wrapMode: Text.Wrap
            text: modelData
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Repeater {
        model: blk.v.showHits ? [blk.v.referenceHits, blk.v.ownerHits] : []
        Column {
            id: strip
            required property var modelData
            required property int index
            width: blk.width
            spacing: Theme.space1
            objectName: index === 0 ? "toneDrumHitsReference" : "toneDrumHitsOwner"
            Item {
                width: parent.width
                height: 18
                Text {
                    text: strip.modelData.title.toUpperCase()
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
                }
                Text {
                    objectName: strip.objectName + "Count"
                    anchors.right: parent.right
                    text: strip.modelData.countText
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
            Flow {
                width: parent.width
                spacing: Theme.space1
                Repeater {
                    model: strip.modelData.chips
                    Rectangle {
                        id: chip
                        required property var modelData
                        objectName: strip.objectName + "Chip"
                        width: chipText.implicitWidth + 2 * Theme.space2
                        height: 22
                        radius: 3
                        // Used: solid; left out: outlined with its reason, so colour is never the only cue.
                        color: modelData.used ? Theme.raised : "transparent"
                        border.width: 1
                        border.color: modelData.used ? Theme.toneWithin : Theme.borderStrong
                        Text {
                            id: chipText
                            anchors.centerIn: parent
                            text: chip.modelData.label + "  " + chip.modelData.peak
                                  + (chip.modelData.used ? "" : "  (" + chip.modelData.reason + ")")
                            color: chip.modelData.used ? Theme.text : Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                    }
                }
            }
        }
    }

    Text {
        objectName: "toneDrumChainTitle"
        visible: blk.v.cards.length > 0
        height: visible ? implicitHeight : 0
        text: blk.v.chainTitle
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Flickable {
        width: parent.width
        height: blk.v.cards.length > 0 ? 112 : 0
        contentWidth: cardRow.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Row {
            id: cardRow
            spacing: Theme.space2
            Repeater {
                model: blk.v.cards
                ChainStepCard {
                    required property var modelData
                    step: modelData
                    selected: modelData.step === blk.dc.selectedStep
                    onClicked: blk.dc.selectStep(modelData.step)
                }
            }
        }
    }
    Column {
        width: parent.width
        visible: blk.dc.sections.length > 0
        Repeater {
            model: blk.dc.sections
            InsertParamSection {
                width: blk.width
                inserts: blk.dc
                popupParent: blk.popupParent
            }
        }
    }
    Text {
        objectName: "toneDrumAbNote"
        visible: text.length > 0
        height: visible ? implicitHeight : 0
        width: parent.width
        wrapMode: Text.Wrap
        text: blk.v.abNote
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        objectName: "toneDrumNotice"
        visible: text.length > 0
        height: visible ? implicitHeight : 0
        width: parent.width
        wrapMode: Text.Wrap
        text: blk.dc.notice
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        MouseArea { anchors.fill: parent; onClicked: blk.dc.dismissNotice() }
    }
}
