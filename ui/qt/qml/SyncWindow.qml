// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Sync (ADR-0124, amendment of 2026-11-15): LTC timecode. Chase
// follows LTC arriving on one input; Generate writes the session's timecode
// to one output. The rate is the session's timecode rate; the engine refuses
// another. The lamp and the readout are the engine's, and a refusal stays
// in the window until the next accepted change.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property QtObject sync
    property Item mover: win

    width: 420
    height: column.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    visible: sync.open

    MouseArea { anchors.fill: parent }

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    // A port number with − and + beside it, kept within `lowest`..`highest`.
    component PortPicker: Row {
        id: picker
        property string label
        property string prefix
        property int value: 1
        property int highest: 1
        property int lowest: 1
        property bool enabledRow: true
        signal moved(int value)
        spacing: Theme.space1
        opacity: enabledRow ? 1.0 : 0.45
        Text {
            width: 96
            anchors.verticalCenter: parent.verticalCenter
            text: picker.label
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            objectName: picker.objectName + "Down"
            text: "−"; implicitWidth: 24; implicitHeight: 22
            available: picker.enabledRow && picker.value > picker.lowest
            onClicked: if (picker.value > picker.lowest) picker.moved(picker.value - 1)
        }
        Rectangle {
            width: 64; height: 22
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.borderSubtle
            Text {
                objectName: picker.objectName + "Value"
                anchors.centerIn: parent
                text: picker.prefix + picker.value
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
        }
        SButton {
            objectName: picker.objectName + "Up"
            text: "+"; implicitWidth: 24; implicitHeight: 22
            available: picker.enabledRow && picker.value < picker.highest
            onClicked: if (picker.value < picker.highest) picker.moved(picker.value + 1)
        }
    }

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        spacing: Theme.space2

        Item {
            width: parent.width
            height: 22
            MouseArea {
                anchors.fill: parent
                property point grab
                onPressed: (m) => grab = Qt.point(m.x, m.y)
                onPositionChanged: (m) => {
                    const room = win.mover.parent
                    win.mover.x = Math.max(0, Math.min(room.width - win.width, win.mover.x + m.x - grab.x))
                    win.mover.y = Math.max(0, Math.min(room.height - win.height, win.mover.y + m.y - grab.y))
                }
            }
            Text {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                text: "Sync"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "syncClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                onClicked: win.sync.open = false
            }
        }

        // --- what the engine runs: lamp, status, timecode ---
        Rectangle {
            width: parent.width
            height: readout.implicitHeight + 2 * Theme.space2
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.borderSubtle
            Column {
                id: readout
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
                spacing: 2
                Text {
                    text: "LTC"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                }
                Row {
                    spacing: Theme.space2
                    Rectangle {
                        objectName: "syncLamp"
                        anchors.verticalCenter: parent.verticalCenter
                        width: 12; height: 12; radius: 6
                        color: {
                            switch (win.sync.statusKind) {
                            case "locked":
                            case "generating": return Theme.input
                            case "freewheel":
                            case "searching": return Theme.caution
                            case "nosignal": return Theme.alarm
                            default: return Theme.meterWell
                            }
                        }
                    }
                    Text {
                        id: tcText
                        objectName: "syncTimecode"
                        text: win.sync.timecode
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textCounter; features: { "tnum": 1 } }
                    }
                    Text {
                        objectName: "syncStatus"
                        anchors.baseline: tcText.baseline
                        text: win.sync.status
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                }
                Text {
                    objectName: "syncInForce"
                    text: win.sync.inForce
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
        }

        // --- the picks ---
        Row {
            spacing: Theme.space1
            Text {
                width: 96
                anchors.verticalCenter: parent.verticalCenter
                text: "Mode"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Repeater {
                model: ["Off", "Chase", "Generate"]
                SButton {
                    required property string modelData
                    required property int index
                    objectName: "syncMode" + modelData
                    text: modelData
                    implicitWidth: 76; implicitHeight: 22
                    active: win.sync.mode === index
                    onClicked: win.sync.mode = index
                }
            }
        }
        Row {
            spacing: Theme.space1
            opacity: win.sync.mode === 0 ? 0.45 : 1.0
            Text {
                width: 96
                anchors.verticalCenter: parent.verticalCenter
                text: "Frame rate"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Repeater {
                model: win.sync.rates
                SButton {
                    required property string modelData
                    required property int index
                    objectName: "syncRate" + index
                    text: modelData
                    implicitWidth: 56; implicitHeight: 22
                    available: win.sync.mode !== 0
                    active: win.sync.rate === index
                    onClicked: win.sync.rate = index
                }
            }
        }
        PortPicker {
            objectName: "syncInput"
            label: "Chase input"
            prefix: "in_"
            value: win.sync.input
            highest: win.sync.inputCount
            enabledRow: win.sync.mode === 1
            onMoved: (v) => win.sync.input = v
        }
        PortPicker {
            objectName: "syncOutput"
            label: "Generate output"
            prefix: "out_"
            value: win.sync.output
            highest: win.sync.outputCount
            lowest: 3
            enabledRow: win.sync.mode === 2
            onMoved: (v) => win.sync.output = v
        }
        Row {
            spacing: Theme.space1
            SButton {
                objectName: "syncApply"
                primary: true
                text: "Apply"
                implicitWidth: 76; implicitHeight: 24
                available: win.sync.available && win.sync.edited
                onClicked: win.sync.apply()
            }
            SButton {
                objectName: "syncRevert"
                text: "Revert"
                implicitWidth: 76; implicitHeight: 24
                bold: false
                available: win.sync.edited
                onClicked: win.sync.revert()
            }
        }

        Text {
            objectName: "syncTrouble"
            width: parent.width
            visible: text.length > 0
            wrapMode: Text.Wrap
            text: win.sync.trouble
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }

        Text {
            objectName: "syncRefusal"
            width: parent.width
            visible: text.length > 0
            wrapMode: Text.Wrap
            text: win.sync.available ? win.sync.refusal : "This engine has no LTC sync."
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }

        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: "Chase locates and plays the transport to follow the LTC on its input, and never locates during a take. Generate writes the session's timecode to its output while the transport rolls; out_1 and out_2 are the monitor mix and are not offered. The rate must match the session's timecode."
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }
}
