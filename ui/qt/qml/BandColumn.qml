// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band's column of the banded panel (docs/design/multiband-faceplate.md
// section 3.2): a header in the band's colour with its name, Hz span and the
// solo (S) and bypass (B) buttons, then a gain-reduction bar with its value
// and the band's knobs in the same colour. The name comes from the plug-in's
// layout hint and the span from the live crossovers; nothing here knows which
// plug-in it draws. Solo dims the other bands' headers; bypass greys its own.
import QtQuick
import Sonora

Item {
    id: col
    required property var inserts
    required property int bandIndex
    // The model's entry (InsertModel::panelBands columns).
    required property var column
    property bool anySolo: false
    property real columnWidth: Theme.bandColumnMin
    readonly property bool hot: hover.hovered
    readonly property color hue: Theme.bandColours[column.slot]
    readonly property bool soloed: column.solo.on === true
    readonly property bool bypassed: column.bypass.on === true
    readonly property bool dimmed: anySolo && !soloed
    readonly property var meter: column.grId !== undefined && inserts.panelMeterValues[column.grId] !== undefined
                                 ? inserts.panelMeterValues[column.grId] : ({ valid: false })
    readonly property real inner: columnWidth - 2 * 6
    readonly property real cellWidth: Math.floor((inner - Theme.bandGrWidth - 6 - 4) / 2)
    readonly property real bodyHeight: 6 + 14 + Theme.space1 + Math.max(Theme.bandGrHeight, grid.implicitHeight) + 6

    objectName: "bandColumn_" + bandIndex
    width: columnWidth
    height: Theme.bandHeaderHeight + bodyHeight

    HoverHandler { id: hover }

    Rectangle {
        id: header
        objectName: "bandHeader_" + col.bandIndex
        width: parent.width
        height: Theme.bandHeaderHeight
        radius: Theme.radius
        color: col.bypassed ? Theme.raised
               : col.dimmed ? Qt.rgba(col.hue.r, col.hue.g, col.hue.b, Theme.bandDimAlpha)
               : col.hue
        Text {
            id: nameText
            objectName: "bandName_" + col.bandIndex
            anchors { left: parent.left; leftMargin: 6; right: buttons.left; rightMargin: 4; top: parent.top; topMargin: 4 }
            elide: Text.ElideRight
            text: col.column.name
            color: col.bypassed ? Theme.textTertiary : col.dimmed ? Theme.text : Theme.textOnAccent
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.Bold; letterSpacing: 0.5 }
        }
        Text {
            objectName: "bandSpan_" + col.bandIndex
            anchors { left: parent.left; leftMargin: 6; right: buttons.left; rightMargin: 4; bottom: parent.bottom; bottomMargin: 4 }
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 9
            text: col.column.span
            color: nameText.color
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Row {
            id: buttons
            anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
            spacing: 4
            SButton {
                objectName: "bandSolo_" + col.bandIndex
                visible: col.column.solo.key !== undefined
                text: "S"
                implicitWidth: 24
                implicitHeight: 24
                active: col.soloed
                activeColour: Theme.solo
                tip: "Solo " + col.column.name
                onClicked: col.inserts.paramStep(col.column.solo.key, col.soloed ? 0 : 1)
            }
            SButton {
                objectName: "bandBypass_" + col.bandIndex
                visible: col.column.bypass.key !== undefined
                text: "B"
                implicitWidth: 24
                implicitHeight: 24
                active: col.bypassed
                activeColour: Theme.textTertiary
                tip: "Bypass " + col.column.name
                onClicked: col.inserts.paramStep(col.column.bypass.key, col.bypassed ? 0 : 1)
            }
        }
    }

    Rectangle {
        id: body
        y: Theme.bandHeaderHeight
        width: parent.width
        height: col.bodyHeight
        radius: Theme.radius
        color: col.hot ? Theme.hover : Theme.raised

        Row {
            id: grRow
            x: 6
            y: 6
            width: col.inner
            height: 14
            Text {
                text: "GR"
                width: parent.width / 2
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                objectName: "bandGrText_" + col.bandIndex
                width: parent.width / 2
                horizontalAlignment: Text.AlignRight
                text: gr.readout
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
        }
        BandGrBar {
            id: gr
            objectName: "bandGr_" + col.bandIndex
            x: 6
            y: grRow.y + grRow.height + Theme.space1
            valid: col.meter.valid === true
            value: col.meter.value !== undefined ? col.meter.value : 0
            hue: col.hue
            off: col.bypassed
        }
        Grid {
            id: grid
            objectName: "bandKnobs_" + col.bandIndex
            x: 6 + Theme.bandGrWidth + 6
            y: gr.y
            columns: 2
            columnSpacing: 4
            rowSpacing: 4
            opacity: col.bypassed ? 0.45 : col.dimmed ? 0.7 : 1
            Repeater {
                model: col.column.knobs.length
                Item {
                    id: cell
                    required property int index
                    readonly property var info: col.column.knobs[index] ?? ({ label: "", name: "", param: {} })
                    readonly property var now: col.inserts.panelValues[info.param.key] ?? ({ text: "", position: 0, step: -1 })
                    width: col.cellWidth
                    height: 84
                    Text {
                        id: label
                        objectName: "bandKnobLabel_" + col.bandIndex + "_" + cell.index
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: cell.info.label
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        MouseArea { id: labelArea; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
                        Tip { text: cell.info.name; shown: labelArea.containsMouse }
                    }
                    Knob {
                        objectName: "bandKnob_" + col.bandIndex + "_" + cell.info.param.key
                        y: 16
                        anchors.horizontalCenter: parent.horizontalCenter
                        diameter: Theme.bandKnobSize
                        accent: col.hue
                        position: cell.now.position
                        origin: cell.info.param.origin
                        defaultPosition: cell.info.param.defaultPosition
                        laneActive: cell.info.param.automated === true
                        accessibleName: col.column.name + " " + cell.info.name
                        onBegin: col.inserts.paramBegin()
                        onMoved: (p) => col.inserts.paramPosition(cell.info.param.key, p)
                        onEnd: col.inserts.paramEnd()
                        onReset: col.inserts.paramReset(cell.info.param.key)
                    }
                    Text {
                        objectName: "bandKnobReadout_" + col.bandIndex + "_" + cell.index
                        y: 16 + Theme.bandKnobSize + 12 + 2
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 10
                        text: cell.now.text
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                    }
                }
            }
        }
    }
}
