// SPDX-License-Identifier: GPL-3.0-or-later
//
// "From reference..." in the Mix Assistant window: a path to a local WAV, MP3 or
// BWF (the appliance has no file manager), the analysis with its stage and
// Cancel, the report per stem with the grade of every row, and Apply, which
// asks the planner for the usual diff. Every sentence and what is enabled
// comes from RefxPanelModel; the audio never leaves the machine and the
// panel only shows numbers.
import QtQuick
import QtQuick.Dialogs
import Sonora

Column {
    id: panel
    required property QtObject refx
    required property ShellModel shell
    objectName: "refxPanel"
    spacing: Theme.space2

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    function gradeColour(key) {
        if (key === "matched") return Theme.accent
        if (key === "approximate") return Theme.caution
        return Theme.textTertiary
    }

    Overline { text: "FROM REFERENCE" }

    Text {
        objectName: "refxUnavailable"
        width: parent.width
        visible: !panel.refx.available
        wrapMode: Text.Wrap
        text: panel.refx.unavailableText
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Row {
        spacing: Theme.space2
        visible: panel.refx.available
        Rectangle {
            width: panel.width - 300 - 3 * Theme.space2
            height: 28
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: pathInput.activeFocus ? Theme.accent : Theme.borderSubtle
            TextInput {
                id: pathInput
                objectName: "refxPath"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                enabled: !panel.refx.running
                color: Theme.text
                selectionColor: Theme.selectionFill
                selectedTextColor: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                text: panel.refx.path
                onTextEdited: panel.refx.path = text
                onActiveFocusChanged: panel.shell.setTextEntry(activeFocus)
                Keys.onReturnPressed: panel.refx.analyse()
                Keys.onEscapePressed: panel.refx.cancel()
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: pathInput.text.length === 0
                    text: "path to a .wav, .bwf or .mp3 reference"
                    color: Theme.textTertiary
                    font: pathInput.font
                }
            }
        }
        SButton {
            objectName: "refxBrowse"
            text: "Browse..."
            implicitWidth: 92; implicitHeight: 28
            available: !panel.refx.running
            onClicked: if (available) refxFileDialog.open()
            Accessible.name: "Choose a reference file"
        }
        SButton {
            objectName: "refxAnalyse"
            primary: true
            text: "Analyse"
            implicitWidth: 92; implicitHeight: 28
            available: panel.refx.canAnalyse
            onClicked: if (available) panel.refx.analyse()
        }
        SButton {
            objectName: "refxCancel"
            text: "Cancel"
            implicitWidth: 92; implicitHeight: 28
            available: panel.refx.running
            onClicked: if (available) panel.refx.cancel()
        }
    }

    Text {
        objectName: "refxProgress"
        visible: panel.refx.running
        text: panel.refx.stageText + (panel.refx.percent >= 0 ? " " + panel.refx.percent + "%" : "...")
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    // A held notice: stays until the next action, with a way to dismiss it.
    Row {
        objectName: "refxNoticeRow"
        width: parent.width
        visible: panel.refx.notice.length > 0
        spacing: Theme.space2
        Text {
            objectName: "refxNotice"
            width: parent.width - 28 - Theme.space2
            wrapMode: Text.Wrap
            text: panel.refx.notice
            color: panel.refx.noticeKind === "alarm" ? Theme.alarm : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            text: "×"; implicitWidth: 24; implicitHeight: 24; fontPx: Theme.textBody
            onClicked: panel.refx.dismissNotice()
        }
    }

    Column {
        width: parent.width
        visible: panel.refx.state === "report"
        spacing: Theme.space1
        Text {
            objectName: "refxReference"
            text: panel.refx.referenceLine + (panel.refx.referenceLine.length > 0 ? "  -  " : "") + panel.refx.separationLine
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        // The lossy-source badge and its warning sit with the notes (ADR-0350).
        Text {
            objectName: "refxLossyBadge"
            visible: panel.refx.lossySource
            text: panel.refx.lossyBadge
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
        Text {
            objectName: "refxLossyWarning"
            width: parent.width
            visible: panel.refx.lossySource
            wrapMode: Text.Wrap
            text: panel.refx.lossyWarning
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            objectName: "refxNonCommercial"
            width: parent.width
            visible: panel.refx.nonCommercial
            wrapMode: Text.Wrap
            text: "The separation model is non-commercial: this analysis is for your own use."
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Repeater {
            model: panel.refx.stems
            Column {
                required property var modelData
                width: panel.width
                Text {
                    text: modelData.role
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                }
                Repeater {
                    model: modelData.rows
                    Column {
                        required property var modelData
                        width: panel.width
                        Row {
                            spacing: Theme.space2
                            Text {
                                width: 76
                                text: modelData.kind
                                color: Theme.textSecondary
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                            }
                            Text {
                                width: panel.width - 76 - 92 - 2 * Theme.space2
                                elide: Text.ElideRight
                                text: modelData.value
                                color: Theme.text
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                            }
                            Text {
                                width: 92
                                text: modelData.grade
                                color: panel.gradeColour(modelData.gradeKey)
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                            }
                        }
                        Text {
                            x: 76 + Theme.space2
                            width: panel.width - x
                            visible: text.length > 0
                            wrapMode: Text.Wrap
                            text: modelData.reason
                            color: Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                    }
                }
            }
        }
        Repeater {
            model: panel.refx.unreached
            Text {
                required property string modelData
                width: panel.width
                wrapMode: Text.Wrap
                text: modelData
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
        SButton {
            objectName: "refxApply"
            text: "Use as style"
            implicitWidth: 120; implicitHeight: 28
            available: panel.refx.canApply
            onClicked: if (available) panel.refx.apply()
        }
    }

    FileDialog {
        id: refxFileDialog
        objectName: "refxFileDialog"
        title: "Reference audio"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Audio (*.wav *.bwf *.mp3)"]
        onAccepted: panel.refx.path = selectedFile.toString().replace(/^file:\/\//, "")
    }
}
