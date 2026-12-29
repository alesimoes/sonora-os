// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trim faceplate (ADR-0345, docs/design/faceplate-tonaltrim.md), which
// InsertPanel loads above the generic sections when the plug-in declares a
// trim layout: one bar per band of what the trim applied (0 dB in the middle,
// the full height is the curve's own limit, whatever the Range knob says),
// the Range guide, a mark where the excess the analysis found, the in and out
// meters, the saturation lamp and its warning, and, first of all, the
// reference file box (load, what is loaded, in use or not, why refused).
// No frame, no bars: a bar at zero would read as a trim doing nothing.
// The knobs stay in the sections under it; this only draws what the plug-in
// publishes and asks the model for the file.
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import Sonora

Column {
    id: panel
    required property var inserts
    // False while the panel's Advanced is closed: the role row waits there.
    property bool advanced: true
    readonly property var learn: trim.learn ?? ({})
    readonly property var trim: inserts.panelTrim
    readonly property bool live: trim.live === true
    readonly property int bars: trim.active === true ? trim.bars : 0
    readonly property real wellHeight: 96
    readonly property real limit: trim.appliedLimit > 0 ? trim.appliedLimit : 3
    readonly property real excessLimit: trim.excessLimit > 0 ? trim.excessLimit : 12
    readonly property real gap: 2
    readonly property real barWidth: bars > 0 ? Math.max(3, (width - gap * (bars - 1)) / bars) : 0

    function appliedAt(i) { const v = trim.applied; return v !== undefined && i < v.length ? v[i] : 0 }
    function excessAt(i) { const v = trim.excess; return v !== undefined && i < v.length ? v[i] : 0 }
    function sustainedAt(i) { const v = trim.sustained; return v !== undefined && i < v.length && v[i] === true }
    readonly property var role: trim.role ?? ({})
    readonly property bool levelMatched: trim.levelMatched === true
    readonly property bool fileLoaded: (trim.file.path ?? "").length > 0
    readonly property bool fileInUse: trim.file.selected !== false
    readonly property string fileError: trim.file.error ?? ""
    // Set by a choice in the dialog: once the engine answers with the file
    // loaded, the Target choice goes to File by itself.
    property bool selectOnLoad: false
    readonly property bool fileBusy: trim.file.busy === true
    onFileLoadedChanged: selectLoaded()
    // Another file over a loaded one: only the answer (busy ending) tells.
    onFileBusyChanged: selectLoaded()
    function useFile() {
        const key = trim.file.selectKey ?? ""
        if (key.length > 0) inserts.paramStep(key, trim.file.selectStep)
    }
    function selectLoaded() {
        if (!selectOnLoad || trim.file.busy === true) return
        // Refused: nothing new to put in use, and the reason is shown.
        if ((trim.file.error ?? "").length > 0) { selectOnLoad = false; return }
        if (!fileLoaded) return
        selectOnLoad = false
        if (!fileInUse) useFile()
    }
    function meterText(m) { return m !== undefined && m.valid === true ? m.value.toFixed(1) + " dB" : "--" }

    readonly property bool before: inserts.panelSlotInfo.bypass === true
    function listen(toBefore) {
        if (before !== toBefore) inserts.toggleBypass(inserts.panelTrack, inserts.panelSlot)
    }

    objectName: "trimPanel"
    spacing: Theme.space2

    // The one press: measure the passage, then stay put.
    Row {
        objectName: "trimLearnRow"
        visible: panel.learn.visible === true
        spacing: Theme.space2
        SButton {
            objectName: "trimLearn"
            width: 110
            text: panel.learn.label ?? ""
            active: panel.learn.busy === true
            onClicked: panel.inserts.trimLearn()
            Accessible.role: Accessible.Button
            Accessible.name: "Measure the passage and lock the correction"
        }
        SButton {
            objectName: "trimUnlock"
            width: 84
            visible: panel.learn.held === true
            text: "UNLOCK"
            onClicked: panel.inserts.trimUnlock()
            Accessible.role: Accessible.Button
            Accessible.name: "Follow the track again"
        }
    }
    Text {
        objectName: "trimLearnText"
        visible: panel.learn.visible === true
        width: panel.width
        wrapMode: Text.Wrap
        text: panel.learn.text ?? ""
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    // Before and after: the insert's own bypass, which is in time with the
    // plug-in, under the two words an operator looks for.
    Row {
        spacing: Theme.space2
        SButton {
            objectName: "trimBefore"
            width: 84
            text: "BEFORE"
            active: panel.before
            onClicked: panel.listen(true)
            Accessible.role: Accessible.Button
            Accessible.name: "Hear the track before the plug-in"
        }
        SButton {
            objectName: "trimAfter"
            width: 84
            text: "AFTER"
            active: !panel.before
            onClicked: panel.listen(false)
            Accessible.role: Accessible.Button
            Accessible.name: "Hear the track after the plug-in"
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: panel.before ? "Hearing the track without it" : "Level match on: both at the same loudness"
            visible: panel.before || panel.levelMatched
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    // What the track is: it picks the band that is matched.
    Row {
        objectName: "trimRoleRow"
        visible: panel.advanced && panel.role.visible === true
        spacing: Theme.space2
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "ROLE"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; bold: true }
        }
        ComboBox {
            objectName: "trimRole"
            implicitHeight: 30
            model: panel.role.labels ?? []
            currentIndex: panel.role.step ?? 0
            onActivated: (i) => {
                panel.inserts.paramStep(panel.role.key, i)
                // A choice by hand drops the binding: follow the plug-in again.
                currentIndex = Qt.binding(() => panel.role.step ?? 0)
            }
            Accessible.name: "What the track is"
        }
        Button {
            objectName: "trimRoleSuggested"
            implicitHeight: 30
            visible: (panel.role.suggested ?? -1) > 0
            text: "Use " + (panel.role.suggestedName ?? "") + " (from the track name)"
            onClicked: panel.inserts.paramStep(panel.role.key, panel.role.suggested)
            Accessible.name: text
        }
    }

    // The reference file leads the panel: it was the last row, under the
    // well and every section, where it was not found. One box says how to
    // load it, what is loaded, whether it is in use and why a file was
    // refused. Hidden when the engine does not offer the slot (no
    // plugin.files, no get): a button that cannot work is not shown.
    Rectangle {
        objectName: "trimFileRow"
        visible: panel.trim.file.visible === true
        width: panel.width
        height: visible ? fileColumn.implicitHeight + 2 * Theme.space2 : 0
        radius: Theme.radius
        color: Theme.sunken
        border.color: panel.fileError.length > 0 ? Theme.alarm : panel.fileLoaded ? Theme.accent : Theme.borderSubtle
        Column {
            id: fileColumn
            x: Theme.space2
            y: Theme.space2
            width: parent.width - 2 * Theme.space2
            spacing: Theme.space2
            Text {
                objectName: "trimFileTitle"
                text: "REFERENCE FILE"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; bold: true }
            }
            Row {
                spacing: Theme.space2
                Button {
                    objectName: "trimFileButton"
                    text: panel.fileLoaded ? "Load another reference..." : "Load reference file..."
                    font.bold: true
                    implicitHeight: 34
                    enabled: panel.trim.file.busy !== true
                    onClicked: dialog.open()
                    Accessible.name: "Load the reference file"
                }
                Button {
                    objectName: "trimFileDefault"
                    text: "Clear"
                    implicitHeight: 34
                    visible: panel.fileLoaded
                    enabled: panel.trim.file.busy !== true
                    onClicked: panel.inserts.trimClearFile()
                    Accessible.name: "Clear the reference file"
                }
            }
            Text {
                objectName: "trimFileName"
                width: parent.width
                elide: Text.ElideMiddle
                text: panel.trim.file.busy === true ? "Loading..."
                      : panel.fileLoaded ? "Loaded: " + (panel.trim.file.base ?? panel.trim.file.path)
                      : "No reference loaded"
                color: panel.fileLoaded ? Theme.accent : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; bold: panel.fileLoaded }
            }
            // A file loaded while the choice reads Neutral is not heard: say
            // so and offer the one step that puts it in use.
            Row {
                objectName: "trimFileUseRow"
                visible: panel.fileLoaded && !panel.fileInUse
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Loaded, not in use: Target is not set to File."
                    color: Theme.alarm
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Button {
                    objectName: "trimFileUse"
                    text: "Use it"
                    onClicked: panel.useFile()
                    Accessible.name: "Set Target to File"
                }
            }
            Text {
                objectName: "trimFileError"
                visible: panel.fileError.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                text: "Not loaded: " + panel.fileError
                color: Theme.alarm
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            Text {
                objectName: "trimFileCover"
                visible: panel.fileLoaded && panel.fileInUse && text.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                text: panel.trim.coverText ?? ""
                color: Theme.alarm
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; bold: true }
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            Text {
                objectName: "trimFileHint"
                visible: !panel.fileLoaded
                width: parent.width
                wrapMode: Text.Wrap
                text: "A JSON target (bands_hz, db) or a reference spectrum report (bands_hz, reference_db). "
                      + "Then press the button above and play the passage."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }

    Row {
        spacing: Theme.space3
        Text {
            objectName: "trimReadout"
            text: panel.live ? (panel.trim.readout ?? "") : "no signal data"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            objectName: "trimAbText"
            visible: text.length > 0
            text: panel.trim.abText ?? ""
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Rectangle {
            objectName: "trimSatLamp"
            width: 8; height: 8; radius: 4
            anchors.verticalCenter: parent.verticalCenter
            visible: panel.live
            color: panel.trim.meters.sat.lamp === true ? Theme.alarm : Theme.borderStrong
            Accessible.role: Accessible.Indicator
            Accessible.name: "Saturation"
        }
        Text {
            objectName: "trimAtRange"
            visible: panel.live && text.length > 0
            text: panel.trim.meters.sat.text ?? ""
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Rectangle {
        id: well
        objectName: "trimWell"
        width: panel.width
        height: panel.wellHeight
        radius: Theme.radius
        color: Theme.sunken
        border.color: panel.trim.warning.on === true ? Theme.alarm : Theme.borderSubtle
        clip: true
        Rectangle { width: parent.width; height: 1; y: parent.height / 2; color: Theme.borderStrong }
        // The Range guide: the user's ceiling, both ways from zero.
        Repeater {
            model: [-1, 1]
            Rectangle {
                required property int modelData
                visible: panel.live
                width: well.width; height: 1
                y: well.height / 2 - modelData * Math.min(1, (panel.trim.range ?? 0) / panel.limit) * well.height / 2
                color: Theme.textSecondary
                opacity: 0.5
            }
        }
        Repeater {
            objectName: "trimBars"
            model: panel.live ? panel.bars : 0
            Item {
                required property int index
                readonly property real g: panel.appliedAt(index)
                readonly property real h: Math.min(1, Math.abs(g) / panel.limit) * well.height / 2
                x: index * (panel.barWidth + panel.gap)
                width: panel.barWidth
                height: well.height
                Rectangle {
                    objectName: "trimBar"
                    width: parent.width
                    height: parent.h
                    y: parent.g >= 0 ? well.height / 2 - height : well.height / 2
                    color: panel.sustainedAt(index) ? Theme.alarm : Theme.accent
                }
                Rectangle {
                    objectName: "trimExcess"
                    width: parent.width
                    height: 2
                    y: well.height - Math.min(1, Math.max(0, panel.excessAt(index)) / panel.excessLimit) * well.height
                    color: Theme.textSecondary
                }
            }
        }
    }

    Row {
        spacing: Theme.space3
        Text {
            objectName: "trimInText"
            text: "in " + panel.meterText(panel.trim.meters.in)
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            objectName: "trimOutText"
            text: "out " + panel.meterText(panel.trim.meters.out)
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Text {
        objectName: "trimWarning"
        visible: panel.trim.warning.on === true
        width: panel.width
        wrapMode: Text.Wrap
        text: panel.trim.warning.text ?? ""
        color: Theme.alarm
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }

    FileDialog {
        id: dialog
        objectName: "trimFileDialog"
        title: "Load the reference file (" + (panel.trim.file.name ?? "target") + ")"
        fileMode: FileDialog.OpenFile
        nameFilters: (panel.trim.file.extensions ?? []).length > 0
                     ? [panel.trim.file.name + " (" + panel.trim.file.extensions.map(e => "*." + e).join(" ") + ")"]
                     : []
        onAccepted: {
            panel.selectOnLoad = true
            // The whole URL: the model turns it into a path. Cutting "file://"
            // here left a space in the path as "%20", a file that is not there.
            panel.inserts.trimChooseFile(selectedFile.toString())
            panel.selectLoaded()
        }
    }
}
