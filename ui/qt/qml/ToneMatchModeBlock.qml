// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the neural fit is given (docs/design/tone-match-neural.md 1, 3, 4.4):
// the mode, with the best tier it can reach shown BEFORE the fit, the dry file
// of Paired capture, the budget, Stop when good enough, and Match / Start on
// CPU / Cancel. The ceiling is never a promise: the tier is measured after.
// It draws what ToneMatchNeuralController reports; every sentence and every
// enabled flag is the model's.
import QtQuick
import Sonora

Column {
    id: block
    required property var nc
    readonly property var v: nc.view
    readonly property var en: v.enabled
    // True while the dry file's path is being typed (the appliance has no file manager).
    property bool askingDry: false
    spacing: Theme.space2
    objectName: "toneMatchModeBlock"

    function submitDry() {
        const p = dryField.text.trim()
        if (p.length > 0) nc.chooseDry(p)
        askingDry = false
        dryField.text = ""
    }

    Text {
        text: "MODE"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }

    // The three segments: 240 x 40 at full width, stacked in one column under 680 px.
    Flow {
        id: segments
        width: parent.width
        spacing: Theme.space2
        readonly property bool stacked: width < 680
        Repeater {
            model: block.v.modes
            Rectangle {
                id: seg
                required property var modelData
                objectName: "toneMode_" + modelData.key
                width: segments.stacked ? segments.width : Math.min(240, (segments.width - 2 * segments.spacing) / 3)
                height: 40
                radius: Theme.radius
                color: modelData.selected ? Theme.accent : Theme.raised
                border.width: modelData.selected ? 0 : 1
                border.color: Theme.borderSubtle
                opacity: block.en.mode ? 1.0 : 0.45
                Column {
                    anchors { left: parent.left; right: tag.visible ? tag.left : parent.right
                              verticalCenter: parent.verticalCenter; leftMargin: Theme.space2; rightMargin: Theme.space1 }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: seg.modelData.title
                        color: seg.modelData.selected ? Theme.textOnAccent : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                    }
                    Text {
                        objectName: "toneModeCeiling_" + seg.modelData.key
                        width: parent.width
                        elide: Text.ElideRight
                        text: seg.modelData.subtitle
                        color: seg.modelData.selected ? Theme.textOnAccent : Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
                Rectangle {  // the detector's choice: a tag, not a selection
                    id: tag
                    objectName: "toneModeDetected_" + seg.modelData.key
                    visible: seg.modelData.detected
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Theme.space1 }
                    width: 56
                    height: 16
                    radius: 3
                    color: "transparent"
                    border.color: Theme.borderStrong
                    Text {
                        anchors.centerIn: parent
                        text: "Detected"
                        color: seg.modelData.selected ? Theme.textOnAccent : Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                    }
                }
                MouseArea {
                    id: segArea
                    anchors.fill: parent
                    hoverEnabled: seg.modelData.tooltip.length > 0
                    onClicked: if (block.en.mode) block.nc.setMode(seg.modelData.key)
                }
                Tip {
                    objectName: "toneModeTip_" + seg.modelData.key
                    text: seg.modelData.tooltip
                    shown: segArea.containsMouse
                }
            }
        }
    }

    Text {
        objectName: "toneCeilingSentence"
        width: parent.width
        wrapMode: Text.Wrap
        text: block.v.ceilingSentence
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        objectName: "toneSeparationLine"
        visible: block.v.separationLine.length > 0
        width: parent.width
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: block.v.separationLine
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    // --- the dry of the same take (Paired capture only) ---
    Rectangle {
        id: dryZone
        objectName: "toneDryZone"
        visible: block.v.showDry
        width: parent.width
        height: visible ? 40 : 0
        radius: Theme.radius
        color: Theme.sunken
        border.color: block.v.dryHint.length > 0 ? Theme.caution : Theme.borderSubtle
        opacity: block.en.dryZone ? 1.0 : 0.6
        DropArea {
            anchors.fill: parent
            enabled: block.en.dryZone
            onDropped: (d) => { if (d.hasUrls && d.urls.length > 0) block.nc.chooseDry(d.urls[0].toString()) }
        }
        Text {
            objectName: "toneDryText"
            anchors { left: parent.left; right: dryButtons.left; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
            elide: Text.ElideMiddle
            text: "Dry of the same take  " + (block.v.dryHint.length > 0 ? "" : block.v.dryText)
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Row {
            id: dryButtons
            anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Theme.space1 }
            spacing: Theme.space1
            SButton {
                objectName: "toneChooseDry"
                text: "Choose file..."
                available: block.en.dryZone
                onClicked: if (available) block.askingDry = true
            }
            SButton {
                objectName: "toneClearDry"
                width: 24
                text: "x"
                visible: block.v.dryText !== "No dry file"
                available: block.en.dryZone
                onClicked: if (available) block.nc.clearDry()
            }
        }
    }
    Rectangle {
        visible: block.askingDry
        width: parent.width
        height: visible ? 28 : 0
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.accent
        TextInput {
            id: dryField
            objectName: "toneDryPathField"
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            clip: true
            selectByMouse: true
            focus: block.askingDry
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            onAccepted: block.submitDry()
            Keys.onEscapePressed: block.askingDry = false
            Text {
                visible: dryField.text.length === 0
                anchors.verticalCenter: parent.verticalCenter
                text: "Path of the dry file, then Enter"
                color: Theme.textTertiary
                font: dryField.font
            }
        }
    }
    Text {
        objectName: "toneAlignment"
        visible: block.v.showDry && block.v.alignmentText.length > 0
        width: parent.width
        height: visible ? 16 : 0
        text: block.v.alignmentText
        color: block.v.alignmentCaution ? Theme.caution : Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    // --- budget and stopping ---
    Row {
        spacing: Theme.space2
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "Budget"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            objectName: "toneBudgetFast"
            width: 96; height: 28
            text: "Fast"
            active: !block.v.budgetBest
            available: block.en.budget
            onClicked: if (available) block.nc.setBestBudget(false)
        }
        SButton {
            objectName: "toneBudgetBest"
            width: 96; height: 28
            text: "Best"
            active: block.v.budgetBest
            available: block.en.bestBudget
            tip: block.v.bestTooltip
            onClicked: if (available) block.nc.setBestBudget(true)
        }
        SButton {
            objectName: "toneGoodEnough"
            height: 28
            text: block.v.goodEnough ? "[x] Stop when good enough" : "[ ] Stop when good enough"
            available: block.en.goodEnough
            onClicked: if (available) block.nc.setGoodEnough(!block.v.goodEnough)
        }
    }
    Text {
        objectName: "toneBudgetText"
        width: parent.width
        wrapMode: Text.Wrap
        text: block.v.budgetText
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        objectName: "toneExpectedLine"
        width: parent.width
        height: 16
        text: block.v.expectedLine
        elide: Text.ElideRight
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    // --- start, or confirm the CPU, or cancel ---
    Row {
        spacing: Theme.space2
        SButton {
            objectName: "toneNeuralMatch"
            height: 32
            width: 96
            text: "Match"
            visible: !block.v.confirmCpu && !block.en.stop
            active: block.en.match
            available: block.en.match
            onClicked: if (available) block.nc.match()
        }
        SButton {
            objectName: "toneStartOnCpu"
            height: 32
            width: 96
            text: "Start on CPU"
            visible: block.v.confirmCpu && !block.en.stop
            active: block.en.startOnCpu
            available: block.en.startOnCpu
            onClicked: if (available) block.nc.startOnCpu()
        }
        SButton {
            objectName: "toneNeuralStop"
            height: 32
            width: 88
            text: "Cancel"
            visible: block.en.stop
            onClicked: block.nc.stop()
        }
    }
}
