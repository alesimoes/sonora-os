// SPDX-License-Identifier: GPL-3.0-or-later
//
// The class, source, case, isolation and hit rows of the Tone Match Drum
// window (docs/design/tone-match-drum.md 2.3), the status line and the Match
// and Stop buttons. A control the build cannot honour is off and says why;
// every sentence and every enabled flag is DrumMatchModel's.
import QtQuick
import Sonora

Column {
    id: block
    required property var tm
    readonly property var v: tm.view
    readonly property var en: v.enabled
    signal askPath(string kind)
    spacing: Theme.space2
    objectName: "toneDrumSetup"

    Item {  // class and source
        width: parent.width
        height: 28
        Row {
            spacing: 0
            Repeater {
                model: [ { id: "kick", label: "Kick" }, { id: "snare", label: "Snare" } ]
                SButton {
                    required property var modelData
                    objectName: "drumClass_" + modelData.id
                    width: 96
                    height: 28
                    text: modelData.label
                    active: block.v.cls === modelData.id
                    activeColour: block.v.classCaution ? Theme.caution : Theme.accent
                    available: block.en.classSelect
                    tip: block.v.classHint
                    onClicked: if (available) block.tm.setClass(modelData.id)
                }
            }
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            Text {
                objectName: "drumSourceText"
                anchors.verticalCenter: parent.verticalCenter
                text: "SOURCE  " + block.v.sourceText
                color: block.v.sourceError ? Theme.caution : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            SButton {
                objectName: "drumUseSelection"
                width: 136
                text: "Use timeline selection"
                available: block.en.source
                onClicked: if (available) block.tm.useSelection()
            }
        }
    }

    Row {  // case: C, S, M with the tier each can reach
        spacing: Theme.space2
        Repeater {
            model: block.v.modes
            Rectangle {
                id: seg
                required property var modelData
                objectName: "drumMode_" + modelData.id
                width: 184
                height: 40
                radius: Theme.radiusSmall
                color: modelData.selected ? Theme.accent : Theme.raised
                border.width: 1
                border.color: modelData.selected ? Theme.accent : Theme.borderSubtle
                opacity: modelData.enabled ? 1.0 : 0.5
                Column {
                    anchors.centerIn: parent
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: seg.modelData.letter + "  " + seg.modelData.name
                        color: seg.modelData.selected ? Theme.textOnAccent : (seg.modelData.enabled ? Theme.text : Theme.textTertiary)
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: seg.modelData.tier
                        color: seg.modelData.selected ? Theme.textOnAccent : Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: seg.modelData.enabled && block.en.mode
                    onClicked: block.tm.setCase(seg.modelData.id)
                }
            }
        }
    }

    Item {  // "This is a mix" and what the detector found
        width: parent.width
        height: 24
        SButton {
            objectName: "drumIsMix"
            text: block.v.isMix ? "[x] This is a mix" : "[ ] This is a mix"
            available: block.en.mode
            onClicked: if (available) block.tm.setIsMix(!block.v.isMix)
        }
        Text {
            objectName: "drumDetected"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: block.v.detectedText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Item {  // the processed print, case C only
        visible: block.v.printVisible
        width: parent.width
        height: visible ? 24 : 0
        Text {
            objectName: "drumPrintText"
            anchors { left: parent.left; right: choosePrint.left; verticalCenter: parent.verticalCenter
                      rightMargin: Theme.space2 }
            text: "PROCESSED PRINT  " + block.v.printText
            elide: Text.ElideMiddle
            color: block.v.printError ? Theme.caution : Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        SButton {
            id: choosePrint
            objectName: "drumChoosePrint"
            anchors.right: parent.right
            text: "Choose file..."
            available: block.en.print
            onClicked: if (available) block.askPath("print")
        }
    }

    Item {  // isolation: a drum stem model or HPSS, and its licence
        width: parent.width
        height: 24
        opacity: block.en.isolation ? 1.0 : 0.5
        Text {
            id: isoLabel
            anchors.verticalCenter: parent.verticalCenter
            text: "ISOLATION"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Row {
            anchors { left: isoLabel.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            SButton {
                objectName: "drumBackendStem"
                width: 140
                text: "Drum stem model"
                active: block.v.backendStem
                activeColour: block.v.backendMarked ? Theme.caution : Theme.accent
                available: block.en.backendStem
                tip: block.v.stemAvailable ? block.v.stemName : "The drum stem model is not installed."
                onClicked: if (available) block.tm.setBackendStem(true)
            }
            SButton {
                objectName: "drumBackendHpss"
                width: 140
                text: "HPSS (local)"
                active: !block.v.backendStem
                available: block.en.backendHpss
                onClicked: if (available) block.tm.setBackendStem(false)
            }
            Rectangle {  // NC tag: the stem model's licence is non-commercial
                visible: block.v.ncTag
                objectName: "drumNcTag"
                anchors.verticalCenter: parent.verticalCenter
                width: 56; height: 16; radius: 2
                color: "transparent"
                border.width: 1
                border.color: Theme.caution
                Text {
                    anchors.centerIn: parent
                    text: "NC model"
                    color: Theme.caution
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
                MouseArea { id: ncArea; anchors.fill: parent; hoverEnabled: true }
                Tip {
                    text: "This model's licence is non-commercial. Check it before you use the result commercially."
                    shown: ncArea.containsMouse
                }
            }
        }
    }
    Item {
        width: parent.width
        height: 16
        Text {
            objectName: "drumIsolationNote"
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.isolationNote
            color: block.v.isolationNoteCaution ? Theme.caution : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            objectName: "drumUsedBackend"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: block.v.usedBackend
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    ToneMatchDrumHits { width: parent.width; tm: block.tm }

    Item {  // status, Stop when good enough, Match, Stop
        width: parent.width
        height: 32
        Text {
            objectName: "drumStatus"
            anchors { left: parent.left; right: goodEnough.left; verticalCenter: parent.verticalCenter
                      rightMargin: Theme.space2 }
            text: block.v.status
            elide: Text.ElideRight
            color: block.v.held ? Theme.caution : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            id: goodEnough
            objectName: "drumGoodEnough"
            anchors { right: buttons.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            text: block.v.goodEnough ? "[x] Stop when good enough" : "[ ] Stop when good enough"
            available: block.en.goodEnough
            onClicked: if (available) block.tm.setGoodEnough(!block.v.goodEnough)
        }
        Row {
            id: buttons
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            SButton {
                objectName: "drumMatch"
                height: 32
                width: 96
                text: "Match"
                active: block.en.match
                available: block.en.match
                onClicked: if (available) block.tm.match()
            }
            SButton {
                objectName: "drumStop"
                height: 32
                width: 72
                text: "Stop"
                visible: block.en.stop
                onClicked: block.tm.stop()
            }
        }
    }
}
