// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Seat tab of the Vocal Glue window (docs/design/vocal-glue-window.md
// 1.1): the lead and the bed, the reference with its region, Analyse, nine
// feature rows and the proposal as blocks with checkboxes. The parameter
// cells of the selected block are the Insert panel's own (InsertParamSection).
// It draws VocalGlueController.seat and sends its gestures back; what is
// enabled, and every sentence, is decided by SeatModel.
import QtQuick
import Sonora

Column {
    id: tab
    required property var vg
    required property var popupParent
    readonly property var v: vg.seat
    readonly property var en: v.enabled
    signal askPath(string kind)
    spacing: Theme.space2
    objectName: "vocalGlueSeat"

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    component Line: Item {
        property alias label: lab.text
        property alias value: val.text
        property color valueColour: Theme.textSecondary
        property string valueName
        width: parent.width
        height: 24
        Overline { id: lab; width: 76; anchors.verticalCenter: parent.verticalCenter }
        Text {
            id: val
            objectName: parent.valueName
            anchors { left: lab.right; right: parent.right; verticalCenter: parent.verticalCenter }
            elide: Text.ElideMiddle
            color: parent.valueColour
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Line { label: "LEAD"; value: tab.v.leadName.length > 0 ? tab.v.leadName : "none"; valueColour: Theme.text; valueName: "vgSeatLead" }
    Line { label: "BED"; value: tab.v.bedText; valueName: "vgSeatBed" }

    Item {
        width: parent.width
        height: 24
        Overline { id: regLab; text: "REGION"; width: 76; anchors.verticalCenter: parent.verticalCenter }
        Text {
            objectName: "vgSeatRegion"
            anchors { left: regLab.right; right: regButtons.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
            elide: Text.ElideRight
            text: tab.v.regionText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Row {
            id: regButtons
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space1
            visible: tab.v.hasReference && tab.en.suggest
            SButton {
                objectName: "vgSeatSuggest"
                width: 96
                text: "Suggest 20 s"
                available: tab.en.suggest
                onClicked: if (available) tab.vg.suggest()
            }
            SButton {
                objectName: "vgSeatUseRegion"
                width: 96
                text: "Use region"
                active: tab.en.useRegion
                available: tab.en.useRegion
                onClicked: if (available) tab.vg.useRegion()
            }
        }
    }

    Item {
        width: parent.width
        height: 24
        Overline { id: refLab; text: "REFERENCE"; width: 76; anchors.verticalCenter: parent.verticalCenter }
        Text {
            objectName: "vgSeatReference"
            anchors { left: refLab.right; right: refButtons.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
            elide: Text.ElideMiddle
            text: tab.v.referenceName
            color: tab.v.state === "reference_invalid" ? Theme.alarm : Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Row {
            id: refButtons
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space1
            SButton {
                objectName: "vgSeatIsolation"
                width: 120
                text: "Vocal in a mix"
                active: tab.v.isolationOn
                available: tab.en.isolation
                tip: "Isolate the vocal of the reference locally before it is measured."
                onClicked: if (available) tab.vg.setIsolationOn(!tab.v.isolationOn)
            }
            SButton {
                objectName: "vgSeatChooseFile"
                width: 112
                text: "Choose file..."
                available: tab.en.chooseReference
                onClicked: if (available) tab.askPath("reference")
            }
        }
    }

    Text {
        objectName: "vgSeatStatus"
        width: parent.width
        height: 16
        text: tab.v.status
        elide: Text.ElideRight
        color: tab.v.alarm ? Theme.alarm : (tab.v.held ? Theme.caution : Theme.textSecondary)
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Item {
        width: parent.width
        height: 32
        SButton {
            id: analyse
            objectName: "vgSeatAnalyse"
            width: 104
            height: 32
            primary: true
            text: "Analyse"
            active: tab.en.analyse
            available: tab.en.analyse
            onClicked: if (available) tab.vg.analyse()
        }
        Text {
            id: progressText
            objectName: "vgSeatProgressText"
            visible: tab.v.showProgress
            anchors { left: analyse.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.space2 }
            text: tab.v.progressText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Rectangle {
            visible: tab.v.showProgress
            anchors { left: progressText.right; right: stopButton.left; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
            height: 8
            radius: 4
            color: Theme.sunken
            Rectangle {
                width: tab.v.budget > 0 ? parent.width * tab.v.evaluation / tab.v.budget : 0
                height: parent.height
                radius: 4
                color: Theme.accent
            }
        }
        SButton {
            id: stopButton
            objectName: "vgSeatStop"
            anchors.right: parent.right
            height: 32
            width: 72
            text: "Stop"
            visible: tab.en.stop
            onClicked: tab.vg.cancel()
        }
    }

    Item {
        visible: tab.v.features.length > 0
        width: parent.width
        height: visible ? 16 : 0
        Overline { text: "SEAT FEATURES" }
        Text {
            objectName: "vgSeatWithin"
            anchors.right: parent.right
            text: "WITHIN " + tab.v.withinCount + " / " + tab.v.judgedCount
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold }
        }
    }
    Repeater {
        model: tab.v.features
        VocalGlueFeatureRow {
            required property var modelData
            width: tab.width
            feature: modelData
        }
    }

    Item {
        visible: tab.v.groups.length > 0
        width: parent.width
        height: visible ? 16 : 0
        Overline { text: "PROPOSAL" }
        Text {
            objectName: "vgSeatChecked"
            anchors.right: parent.right
            text: tab.v.checkedCount + " of " + tab.v.blockCount + " checked"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold }
        }
    }
    Repeater {
        model: tab.v.groups
        Column {
            id: group
            required property var modelData
            width: tab.width
            spacing: Theme.space1
            objectName: "vgGroup_" + modelData.id
            Text {
                height: 20
                verticalAlignment: Text.AlignVCenter
                text: modelData.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
            }
            Repeater {
                model: group.modelData.blocks
                Column {
                    id: blk
                    required property var modelData
                    width: group.width
                    Item {
                        width: parent.width
                        height: 24
                        SButton {
                            id: check
                            objectName: "vgCheck_" + blk.modelData.id
                            width: 24
                            height: 24
                            text: blk.modelData.checked ? "x" : ""
                            active: blk.modelData.checked
                            available: blk.modelData.enabled
                            onClicked: if (available) tab.vg.setChecked(blk.modelData.id, !blk.modelData.checked)
                        }
                        Text {
                            id: blockName
                            anchors { left: check.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                            width: 150
                            elide: Text.ElideRight
                            text: blk.modelData.name
                            color: blk.modelData.enabled ? Theme.text : Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                        }
                        Text {
                            anchors { left: blockName.right; right: chevron.left; verticalCenter: parent.verticalCenter
                                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
                            elide: Text.ElideRight
                            text: blk.modelData.summary
                            color: Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                        }
                        Rectangle {  // edited dot
                            visible: blk.modelData.edited
                            objectName: "vgEditedDot_" + blk.modelData.id
                            anchors { right: chevron.left; verticalCenter: parent.verticalCenter; rightMargin: 2 }
                            width: 6; height: 6; radius: 3
                            color: Theme.caution
                        }
                        SButton {
                            id: chevron
                            objectName: "vgEdit_" + blk.modelData.id
                            anchors.right: parent.right
                            width: 24
                            height: 24
                            visible: blk.modelData.editable
                            text: tab.vg.selectedBlock === blk.modelData.id ? "-" : "v"
                            available: tab.en.edit
                            onClicked: if (available) tab.vg.selectBlock(blk.modelData.id)
                        }
                    }
                    Text {
                        width: parent.width
                        height: visible ? implicitHeight : 0
                        visible: blk.modelData.note.length > 0
                        wrapMode: Text.Wrap
                        leftPadding: 32
                        text: blk.modelData.note
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Column {
                        width: parent.width
                        visible: tab.vg.selectedBlock === blk.modelData.id && tab.vg.sections.length > 0
                        Repeater {
                            model: parent.visible ? tab.vg.sections : []
                            InsertParamSection {
                                width: blk.width
                                inserts: tab.vg
                                popupParent: tab.popupParent
                            }
                        }
                    }
                }
            }
            Text {
                width: parent.width
                height: visible ? implicitHeight : 0
                visible: group.modelData.note.length > 0
                objectName: "vgGroupNote_" + group.modelData.id
                wrapMode: Text.Wrap
                leftPadding: 32
                text: group.modelData.note
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }
}
