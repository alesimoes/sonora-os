// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference block of the Tone Match Drum window
// (docs/design/tone-match-drum.md 2.2): the reference file, its waveform with
// the two region handles and the numbered hits on its top edge, and the
// region row. It draws the controller's view and sends its gestures back;
// what is enabled, and every sentence, is decided by DrumMatchModel. The
// appliance has no file manager, so a file is named in a path field.
import QtQuick
import Sonora

Column {
    id: block
    required property var tm
    readonly property var v: tm.view
    readonly property var en: v.enabled
    // "reference", "print" or "": which file the path field is asking for.
    property string asking: ""
    spacing: Theme.space2
    objectName: "toneDrumReference"

    function ask(kind) { asking = kind }
    function submitPath() {
        const p = pathField.text.trim()
        if (p.length === 0) return
        if (asking === "reference") tm.loadReference(p)
        else if (asking === "print") tm.choosePrint(p)
        asking = ""
        pathField.text = ""
    }

    Item {
        width: parent.width
        height: 24
        Text {
            id: overline
            anchors.verticalCenter: parent.verticalCenter
            text: "REFERENCE"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            id: nameText
            objectName: "drumReferenceName"
            anchors { left: overline.right; right: chooseRef.left; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
            text: block.v.referenceName
            elide: Text.ElideMiddle
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            MouseArea { id: nameArea; anchors.fill: parent; hoverEnabled: true }
            Tip { text: block.v.referenceName; shown: nameArea.containsMouse && block.v.referenceName.length > 0 }
        }
        SButton {
            id: chooseRef
            objectName: "drumChooseFile"
            anchors.right: parent.right
            text: "Choose file..."
            available: block.en.chooseFile
            onClicked: if (available) block.asking = "reference"
        }
    }

    Rectangle {
        visible: block.asking.length > 0
        width: parent.width
        height: visible ? 28 : 0
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.accent
        TextInput {
            id: pathField
            objectName: "drumPathField"
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            clip: true
            selectByMouse: true
            focus: block.asking.length > 0
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            onAccepted: block.submitPath()
            Keys.onEscapePressed: block.asking = ""
            Text {
                visible: pathField.text.length === 0
                anchors.verticalCenter: parent.verticalCenter
                text: block.asking === "print" ? "Path of the processed print, then Enter"
                                               : "Path of the reference file, then Enter"
                color: Theme.textTertiary
                font: pathField.font
            }
        }
    }

    // --- the waveform, the region and the hits ---
    Rectangle {
        id: well
        objectName: "drumWaveform"
        width: parent.width
        height: 96
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: block.v.state === "reference_invalid" ? Theme.caution : Theme.borderSubtle
        readonly property real length: Math.max(0.001, block.v.lengthS)
        readonly property real pxPerSecond: width / length

        Text {
            visible: block.v.referenceName.length === 0
            anchors.centerIn: parent
            text: "Drop a reference audio file here"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Canvas {
            anchors.fill: parent
            property var lo: block.tm.minPeaks
            property var hi: block.tm.maxPeaks
            onLoChanged: requestPaint()
            onHiChanged: requestPaint()
            onWidthChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                if (!lo || lo.length === 0) return
                c.strokeStyle = Theme.textSecondary
                c.beginPath()
                const mid = height / 2
                for (let x = 0; x < width; ++x) {
                    const i = Math.min(lo.length - 1, Math.floor(x / width * lo.length))
                    c.moveTo(x + 0.5, mid - hi[i] * mid)
                    c.lineTo(x + 0.5, mid - lo[i] * mid)
                }
                c.stroke()
            }
        }
        Rectangle {  // filled once confirmed, outline while only suggested
            id: region
            visible: block.v.regionEnd > block.v.regionStart && block.v.lengthS > 0
            x: block.v.regionStart * well.pxPerSecond
            width: (block.v.regionEnd - block.v.regionStart) * well.pxPerSecond
            height: parent.height
            color: block.v.regionConfirmed ? Theme.selectionFill : "transparent"
            border.width: 1
            border.color: block.v.regionConfirmed ? Theme.accent : Theme.borderStrong
            opacity: block.v.state === "region_silent" ? 0.5 : 1.0
        }
        Repeater {  // used clean hits are numbered chips, the rest grey ticks
            model: block.v.hits
            Item {
                required property var modelData
                objectName: modelData.chip ? "drumHitMarker_" + modelData.index : "drumHitTick"
                x: modelData.onset * well.pxPerSecond - (modelData.chip ? 8 : 0.5)
                y: 0
                width: modelData.chip ? 16 : 1
                height: modelData.chip ? 12 : 8
                Rectangle {
                    visible: !modelData.chip
                    anchors.fill: parent
                    color: Theme.textTertiary
                }
                Rectangle {
                    visible: modelData.chip
                    anchors.fill: parent
                    radius: 2
                    opacity: modelData.used ? 1.0 : 0.5
                    color: modelData.playing ? Theme.accent : Theme.raised
                    border.width: 1
                    border.color: Theme.borderStrong
                    Text {
                        anchors.centerIn: parent
                        text: modelData.index
                        color: modelData.playing ? Theme.textOnAccent : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
                    }
                }
            }
        }
        Repeater {
            model: [ { edge: "start" }, { edge: "end" } ]
            Item {
                id: handle
                required property var modelData
                readonly property bool isStart: modelData.edge === "start"
                objectName: "drumHandle_" + modelData.edge
                visible: region.visible
                x: (isStart ? block.v.regionStart : block.v.regionEnd) * well.pxPerSecond - width / 2
                width: 24
                height: 96
                activeFocusOnTab: block.en.handles
                function move(seconds) {
                    if (!block.en.handles) return
                    if (isStart) block.tm.dragStart(seconds)
                    else block.tm.dragEnd(seconds)
                }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 2
                    height: parent.height
                    color: (area.drag.active || handle.activeFocus) ? Theme.accent : Theme.text
                }
                Rectangle {  // grip
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 12
                    width: 12; height: 16; radius: 3
                    color: Theme.raised
                    border.color: Theme.borderStrong
                }
                MouseArea {
                    id: area
                    anchors.fill: parent
                    enabled: block.en.handles
                    cursorShape: Qt.SizeHorCursor
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        handle.move((handle.x + m.x) / well.pxPerSecond)
                    }
                    onPressed: handle.forceActiveFocus()
                }
                Keys.onPressed: (e) => {
                    const cur = isStart ? block.v.regionStart : block.v.regionEnd
                    const step = (e.modifiers & Qt.ShiftModifier) ? 1.0 : 0.1
                    if (e.key === Qt.Key_Left) { move(cur - step); e.accepted = true }
                    else if (e.key === Qt.Key_Right) { move(cur + step); e.accepted = true }
                    else if (e.key === Qt.Key_Home) { move(isStart ? 0 : block.v.regionStart + 5); e.accepted = true }
                    else if (e.key === Qt.Key_End) { move(isStart ? block.v.regionEnd - 5 : block.v.lengthS); e.accepted = true }
                }
            }
        }
    }

    Item {
        width: parent.width
        height: 24
        Text {
            objectName: "drumRegionText"
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.regionText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Row {
            anchors.right: parent.right
            spacing: Theme.space2
            SButton {
                objectName: "drumSuggest"
                text: "Suggest 20 s"
                width: 96
                available: block.en.suggest
                onClicked: if (available) block.tm.suggest()
            }
            SButton {
                objectName: "drumUseRegion"
                text: "Use region"
                width: 96
                active: block.en.useRegion
                available: block.en.useRegion
                onClicked: if (available) block.tm.useRegion()
            }
        }
    }
}
