// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference block of the Guitar Rebuild window (docs/design/guitar-rebuild.md
// 2.2): the file, its waveform with the two region handles, Suggest and Use
// region, the guitar bus and Analyse (Stop while it runs, with the iteration
// and the residual). It draws the controller's view and sends gestures back;
// what is enabled, and every sentence, is the model's.
import QtQuick
import Sonora

Column {
    id: block
    required property var gr
    readonly property var v: gr.view
    readonly property var en: v.enabled
    readonly property var lb: gr.labels
    property bool asking: false
    spacing: Theme.space2
    objectName: "guitarRebuildReference"

    function submitPath() {
        const p = pathField.text.trim()
        if (p.length > 0) gr.loadReference(p)
        asking = false
        pathField.text = ""
    }

    Item {
        width: parent.width
        height: 24
        Text {
            id: overline
            anchors.verticalCenter: parent.verticalCenter
            text: block.lb.reference
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            objectName: "guitarReferenceName"
            anchors { left: overline.right; right: choose.left; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
            text: block.v.referenceName
            elide: Text.ElideMiddle
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        SButton {
            id: choose
            objectName: "guitarChooseFile"
            anchors.right: parent.right
            text: block.lb.chooseFile
            available: block.en.chooseFile
            Accessible.name: text
            onClicked: if (available) block.asking = true
        }
    }

    Rectangle {  // the path field: the appliance has no file manager
        visible: block.asking
        width: parent.width
        height: visible ? 28 : 0
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.accent
        TextInput {
            id: pathField
            objectName: "guitarPathField"
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            clip: true
            selectByMouse: true
            focus: block.asking
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            onAccepted: block.submitPath()
            Keys.onEscapePressed: block.asking = false
        }
    }

    Rectangle {  // the waveform and the region
        id: well
        objectName: "guitarWaveform"
        width: parent.width
        height: 96
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: (block.v.state === "reference_invalid") ? Theme.caution : Theme.borderSubtle
        readonly property real pxPerSecond: width / Math.max(0.001, block.v.lengthS)
        Text {
            visible: block.v.referenceName.length === 0
            anchors.centerIn: parent
            text: block.lb.dropHint
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Canvas {
            anchors.fill: parent
            property var lo: block.gr.minPeaks
            property var hi: block.gr.maxPeaks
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
        Rectangle {
            id: region
            visible: block.v.haveRegion && block.v.regionEndS > block.v.regionStartS
            x: block.v.regionStartS * well.pxPerSecond
            width: (block.v.regionEndS - block.v.regionStartS) * well.pxPerSecond
            height: parent.height
            color: block.v.regionConfirmed ? Theme.selectionFill : "transparent"
            border.color: block.v.regionConfirmed ? Theme.accent : Theme.borderStrong
            opacity: block.v.state === "region_silent" ? 0.5 : 1.0
        }
        Repeater {
            model: ["start", "end"]
            Item {
                id: handle
                required property string modelData
                readonly property bool isStart: modelData === "start"
                objectName: "guitarHandle_" + modelData
                visible: region.visible
                x: (isStart ? block.v.regionStartS : block.v.regionEndS) * well.pxPerSecond - width / 2
                width: 24
                height: 96
                activeFocusOnTab: block.en.region
                Accessible.role: Accessible.Slider
                Accessible.name: modelData + " " + block.v.regionReadout
                function move(seconds) {
                    if (!block.en.region) return
                    if (isStart) block.gr.dragStart(seconds)
                    else block.gr.dragEnd(seconds)
                }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 2; height: parent.height
                    color: (area.drag.active || handle.activeFocus) ? Theme.accent : Theme.text
                }
                MouseArea {
                    id: area
                    anchors.fill: parent
                    enabled: block.en.region
                    cursorShape: Qt.SizeHorCursor
                    onPositionChanged: (m) => { if (pressed) handle.move((handle.x + m.x) / well.pxPerSecond) }
                    onPressed: handle.forceActiveFocus()
                }
                Keys.onPressed: (e) => {
                    const cur = isStart ? block.v.regionStartS : block.v.regionEndS
                    const step = (e.modifiers & Qt.ShiftModifier) ? 1.0 : 0.1
                    if (e.key === Qt.Key_Left) { move(cur - step); e.accepted = true }
                    else if (e.key === Qt.Key_Right) { move(cur + step); e.accepted = true }
                    else if (e.key === Qt.Key_Home) { move(isStart ? 0 : block.v.regionStartS + 5); e.accepted = true }
                    else if (e.key === Qt.Key_End) { move(isStart ? block.v.regionEndS - 5 : block.v.lengthS); e.accepted = true }
                }
            }
        }
    }

    Item {
        width: parent.width
        height: 24
        Text {
            objectName: "guitarRegionReadout"
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.regionReadout
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Row {
            anchors.right: parent.right
            spacing: Theme.space1
            SButton {
                objectName: "guitarSuggest"
                text: block.lb.suggest.replace("{length}", "15")
                available: block.en.suggest
                onClicked: if (available) block.gr.suggest()
            }
            SButton {
                objectName: "guitarUseRegion"
                text: block.lb.useRegion
                available: block.en.useRegion
                onClicked: if (available) block.gr.useRegion()
            }
        }
    }

    Item {  // the guitar bus and Analyse / Stop
        width: parent.width
        height: 32
        Text {
            id: busLabel
            anchors.verticalCenter: parent.verticalCenter
            text: block.lb.bus
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        ChoiceDropDown {
            id: busBox
            objectName: "guitarBus"
            anchors { left: busLabel.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            width: 240
            key: block.lb.bus
            labels: block.v.busNames
            current: block.v.busIndex
            enabled: block.en.chooseBus
            popupParent: block
            onPicked: (i) => block.gr.setBus(i)
        }
        Text {
            visible: block.v.busIndex < 0
            anchors { left: busBox.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            text: block.v.busText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Row {  // the tolerance, chosen before Analyse (owner, 2026-12-15); it also sets the fizz limit
            id: tolRow
            objectName: "guitarTolerance"
            anchors { left: busBox.right; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
            spacing: Theme.space1
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: block.lb.tolerance
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
            }
            SButton {
                objectName: "guitarToleranceDown"
                width: 24; height: 24
                text: "-"
                available: block.v.canSetTolerance && block.v.toleranceDb > 0.25
                Accessible.name: block.lb.tolerance + " -"
                onClicked: if (available) block.gr.setTolerance(Math.max(0.25, block.v.toleranceDb - 0.25))
            }
            Text {
                objectName: "guitarToleranceValue"
                anchors.verticalCenter: parent.verticalCenter
                width: 56
                horizontalAlignment: Text.AlignHCenter
                text: block.v.toleranceText
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                Accessible.role: Accessible.StaticText
                Accessible.name: block.lb.tolerance + " " + text
            }
            SButton {
                objectName: "guitarToleranceUp"
                width: 24; height: 24
                text: "+"
                available: block.v.canSetTolerance && block.v.toleranceDb < 6.0
                Accessible.name: block.lb.tolerance + " +"
                onClicked: if (available) block.gr.setTolerance(Math.min(6.0, block.v.toleranceDb + 0.25))
            }
        }
        Text {  // the closed loop's pass and what is left
            visible: block.v.iteration > 0
            objectName: "guitarIteration"
            anchors { right: go.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            text: block.v.iteration + "  " + block.v.residual
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        SButton {
            id: go
            objectName: "guitarAnalyse"
            anchors.right: parent.right
            width: 96; height: 32
            text: block.en.stop ? block.v.stopLabel : block.v.analyseLabel
            active: block.en.stop
            available: block.en.analyse || block.en.stop
            Accessible.name: text
            onClicked: if (block.en.stop) block.gr.stop(); else if (available) block.gr.analyse()
        }
    }
}
