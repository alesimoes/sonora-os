// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference block of the Tone Match window (docs/design/tone-match.md
// 2.2): the reference file, its waveform with the two region handles, the
// class and isolation choices, the DI take, and the native chain search's
// Match and Stop. It draws the controller's view and sends its gestures back;
// what is enabled, and every sentence, is decided by ToneMatchModel. The
// neural flow's mode, budget and Match are in ToneMatchModeBlock, and the one
// status line is the window's.
import QtQuick
import Sonora

Column {
    id: block
    required property var tm
    readonly property var v: tm.view
    readonly property var en: v.enabled
    // "reference" or "di": which file the path field is asking for.
    property string asking: ""
    // The word the class row chose: the isolation toggle names it.
    readonly property string subject: tm.drumMode ? tm.drumClass.charAt(0).toUpperCase() + tm.drumClass.slice(1) : "Guitar"
    spacing: Theme.space2
    objectName: "toneMatchReference"

    function submitPath() {
        const p = pathField.text.trim()
        if (p.length === 0) return
        if (asking === "reference") tm.loadReference(p)
        else if (asking === "di") tm.chooseDi(p)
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
            objectName: "toneReferenceName"
            anchors { left: overline.right; right: chooseRef.left; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
            text: block.v.referenceName
            elide: Text.ElideMiddle
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        SButton {
            id: chooseRef
            objectName: "toneChooseFile"
            anchors.right: parent.right
            text: "Choose file..."
            available: block.en.chooseFile
            onClicked: if (available) block.asking = "reference"
        }
    }

    Rectangle {  // the path field: the appliance has no file manager
        visible: block.asking.length > 0
        width: parent.width
        height: visible ? 28 : 0
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.accent
        TextInput {
            id: pathField
            objectName: "tonePathField"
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
                text: block.asking === "di"
                      ? (block.tm.drumMode ? "Path of your " + block.tm.drumClass + " track, then Enter"
                                           : "Path of the DI take, then Enter")
                      : "Path of the reference file, then Enter"
                color: Theme.textTertiary
                font: pathField.font
            }
        }
    }

    // --- the waveform and the region ---
    Rectangle {
        id: well
        objectName: "toneWaveform"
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
            id: wave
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
        Rectangle {  // the region: filled once confirmed, dashed outline while only suggested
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
        Repeater {
            model: [ { edge: "start" }, { edge: "end" } ]
            Item {
                id: handle
                required property var modelData
                readonly property bool isStart: modelData.edge === "start"
                objectName: "toneHandle_" + modelData.edge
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
                    y: -8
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
            objectName: "toneRegionText"
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.regionText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Row {
            anchors.right: parent.right
            spacing: Theme.space2
            SButton {
                objectName: "toneSuggest"
                text: "Suggest 20 s"
                width: 96
                available: block.en.suggest
                onClicked: if (available) block.tm.suggest()
            }
            SButton {
                objectName: "toneUseRegion"
                text: "Use region"
                width: 96
                active: block.en.useRegion
                available: block.en.useRegion
                onClicked: if (available) block.tm.useRegion()
            }
        }
    }

    Item {
        width: parent.width
        height: 28
        Row {
            id: classRow
            spacing: 0
            Repeater {
                model: ["Guitar", "Kick", "Snare"]
                SButton {
                    required property int index
                    required property string modelData
                    objectName: "toneClass_" + modelData
                    width: 96
                    height: 28
                    text: modelData
                    active: block.tm.drumClass === modelData.toLowerCase()
                    available: block.en.classSelect && !block.en.stop
                    onClicked: if (available) block.tm.setClass(modelData.toLowerCase())
                }
            }
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            SButton {
                objectName: "toneIsolation"
                text: (block.v.isolationOn ? "[x] " : "[ ] ") + block.subject + " in a mix"
                available: block.en.isolation
                onClicked: if (available) block.tm.setIsolationOn(!block.v.isolationOn)
            }
            SButton {
                objectName: "toneBackendHpss"
                width: 110
                text: "HPSS (local)"
                active: !block.v.backendMl
                available: block.en.backend && block.v.isolationOn
                onClicked: if (available) block.tm.setBackendMl(false)
            }
            SButton {
                objectName: "toneBackendMl"
                width: 120
                text: "ML stem model"
                active: block.v.backendMl
                activeColour: block.v.backendMarked ? Theme.caution : Theme.accent
                available: block.en.backend && block.v.isolationOn && block.v.mlAvailable
                tip: block.v.mlAvailable ? "" : "The ML stem model is not installed."
                onClicked: if (available) block.tm.setBackendMl(true)
            }
        }
    }

    Item {
        // The DI belongs to Isolated stem and Mix; Paired capture has a dry file instead.
        visible: block.tm.drumMode || block.tm.neural.view.showDi || block.en.stop
        width: parent.width
        height: visible ? 32 : 0
        Text {
            objectName: "toneDiText"
            anchors { left: parent.left; right: diRow.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
            text: block.tm.drumMode ? block.v.diText : "DI  " + block.v.diText
            elide: Text.ElideRight
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Row {
            id: diRow
            anchors.right: parent.right
            spacing: Theme.space2
            SButton {
                objectName: "toneRecordDi"
                height: 32
                width: 120
                text: "Record DI"
                visible: !block.tm.drumMode
                available: block.en.recordDi
                tip: block.en.recordDi ? "" : "Record a take with the transport, then Choose DI file."
                onClicked: {}
            }
            SButton {
                objectName: "toneChooseDi"
                height: 32
                text: block.tm.drumMode ? "Choose track file..." : "Choose DI file..."
                available: block.en.chooseDi
                onClicked: if (available) block.asking = "di"
            }
            SButton {
                objectName: "toneMatch"
                height: 32
                width: 128
                text: block.tm.drumMode ? "Match" : "Native chain only"
                active: block.tm.drumMode && block.en.match
                available: block.en.match && (block.tm.drumMode || !block.tm.neural.running)
                onClicked: if (available) block.tm.match()
            }
            SButton {
                objectName: "toneStop"
                height: 32
                width: 72
                text: "Stop"
                visible: block.en.stop
                onClicked: block.tm.stop()
            }
        }
    }
}
