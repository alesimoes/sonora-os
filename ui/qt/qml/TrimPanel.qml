// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trim faceplate (ADR-0345, docs/design/faceplate-tonaltrim.md), which
// InsertPanel loads above the generic sections when the plug-in declares a
// trim layout: one bar per band of what the trim applied (0 dB in the middle,
// the full height is the curve's own limit, whatever the Range knob says),
// the Range guide, a mark where the excess the analysis found, the in and out
// meters, the saturation lamp and its warning, and the target file button.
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
    function meterText(m) { return m !== undefined && m.valid === true ? m.value.toFixed(1) + " dB" : "--" }

    objectName: "trimPanel"
    spacing: Theme.space2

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

    // Hidden when the engine does not offer the slot (no plugin.files, no
    // get): a button that cannot work is not shown.
    Row {
        objectName: "trimFileRow"
        visible: panel.trim.file.visible === true
        spacing: Theme.space2
        Button {
            objectName: "trimFileButton"
            text: "File..."
            enabled: panel.trim.file.busy !== true
            onClicked: dialog.open()
            Accessible.name: "Choose the target file"
        }
        Button {
            objectName: "trimFileDefault"
            text: "Default"
            enabled: panel.trim.file.busy !== true && (panel.trim.file.path ?? "").length > 0
            onClicked: panel.inserts.trimClearFile()
        }
        Text {
            objectName: "trimFileName"
            anchors.verticalCenter: parent.verticalCenter
            text: (panel.trim.file.path ?? "").length > 0 ? panel.trim.file.path : "default target"
            elide: Text.ElideLeft
            width: Math.max(80, panel.width - 220)
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    FileDialog {
        id: dialog
        objectName: "trimFileDialog"
        title: panel.trim.file.name ?? "Target file"
        fileMode: FileDialog.OpenFile
        nameFilters: (panel.trim.file.extensions ?? []).length > 0
                     ? [panel.trim.file.name + " (" + panel.trim.file.extensions.map(e => "*." + e).join(" ") + ")"]
                     : []
        onAccepted: panel.inserts.trimChooseFile(selectedFile.toString().replace(/^file:\/\//, ""))
    }
}
