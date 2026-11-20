// SPDX-License-Identifier: GPL-3.0-or-later
//
// One control of the Insert panel (ADR-0304): its name, the control and, for a
// knob or a fader, the value with its unit. The cell is as tall as what is in
// it and never a constant, so a cell cannot spill over its neighbour; the name
// wraps to two lines and, only when it is still cut, a tooltip carries it whole.
// A readout is never cut: the section widens its cells for it (readoutNeed)
// and the text shrinks only when even that is not enough.
import QtQuick
import Sonora

Item {
    id: cell
    required property var modelData
    required property var inserts
    // Where a drop-down draws its list (an item that does not clip).
    property Item popupParent: null
    property real cellWidth: Theme.insertCellMin
    readonly property string control: modelData.control
    readonly property bool row: control === "choices"
    readonly property bool measured: control === "knob" || control === "fader"
    readonly property var now: inserts !== null && inserts.panelValues[modelData.key] !== undefined
                               ? inserts.panelValues[modelData.key]
                               : ({ text: "", position: 0, step: -1 })
    // The width this cell's readout asks for; the section takes the widest.
    readonly property real readoutNeed: measured ? metrics.width + Theme.space2 + 4 : 0

    objectName: "param_" + modelData.key
    width: cellWidth
    height: implicitHeight
    implicitHeight: body.implicitHeight + 2 * Theme.space1

    TextMetrics {
        id: metrics
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        text: cell.now.text
    }

    Column {
        id: body
        y: Theme.space1
        width: cell.width
        spacing: 2

        Text {
            id: nameText
            objectName: "name_" + cell.modelData.key
            width: parent.width
            leftPadding: 2
            rightPadding: 2
            horizontalAlignment: cell.row ? Text.AlignLeft : Text.AlignHCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            text: cell.modelData.name
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            MouseArea { id: nameArea; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
            Tip {
                objectName: "nametip_" + cell.modelData.key
                text: cell.modelData.name
                shown: nameArea.containsMouse && nameText.truncated
            }
        }

        Item {
            visible: cell.control === "knob"
            width: parent.width
            height: knob.implicitHeight
            Knob {
                id: knob
                objectName: "knob_" + cell.modelData.key
                anchors.horizontalCenter: parent.horizontalCenter
                position: cell.now.position
                origin: cell.modelData.origin
                defaultPosition: cell.modelData.defaultPosition
                laneActive: cell.modelData.automated === true
                onBegin: cell.inserts.paramBegin()
                onMoved: (p) => cell.inserts.paramPosition(cell.modelData.key, p)
                onEnd: cell.inserts.paramEnd()
                onReset: cell.inserts.paramReset(cell.modelData.key)
            }
        }

        Item {
            visible: cell.control === "fader"
            width: parent.width
            height: fader.implicitHeight
            Fader {
                id: fader
                objectName: "fader_" + cell.modelData.key
                anchors.horizontalCenter: parent.horizontalCenter
                travel: 56
                position: cell.now.position
                origin: cell.modelData.origin
                defaultPosition: cell.modelData.defaultPosition
                onBegin: cell.inserts.paramBegin()
                onMoved: (p) => cell.inserts.paramPosition(cell.modelData.key, p)
                onEnd: cell.inserts.paramEnd()
                onReset: cell.inserts.paramReset(cell.modelData.key)
            }
        }

        // A switch: lit when on, a click flips it. Compact: the name above it.
        Item {
            visible: cell.control === "toggle"
            width: parent.width
            height: toggle.implicitHeight
            SButton {
                id: toggle
                objectName: "toggle_" + cell.modelData.key
                anchors.horizontalCenter: parent.horizontalCenter
                implicitWidth: Math.max(52, implicitHeight)
                implicitHeight: 26
                text: cell.now.text
                active: cell.now.step === 1
                onClicked: (m) => {
                    if (m.modifiers & Qt.AltModifier)
                        cell.inserts.paramReset(cell.modelData.key)
                    else
                        cell.inserts.paramStep(cell.modelData.key, cell.now.step === 1 ? 0 : 1)
                }
            }
        }

        // The value, with its unit, under a knob or a fader.
        Text {
            id: readout
            objectName: "readout_" + cell.modelData.key
            visible: cell.measured
            width: parent.width
            leftPadding: 2
            rightPadding: 2
            horizontalAlignment: Text.AlignHCenter
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 10
            text: cell.now.text
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }

        // Choices: few and short as segments, otherwise one drop-down.
        Item {
            visible: cell.row
            width: parent.width
            height: choice.item !== null ? choice.item.implicitHeight : 0
            Loader {
                id: choice
                x: 2
                width: parent.width - 4
                sourceComponent: !cell.row ? null
                                 : cell.modelData.choiceStyle === "dropdown" ? dropDown : segments
            }
        }
    }

    Component {
        id: segments
        ChoiceSegments {
            key: cell.modelData.key
            labels: cell.modelData.labels
            current: cell.now.step
            onPicked: (i) => cell.inserts.paramStep(cell.modelData.key, i)
            onReset: cell.inserts.paramReset(cell.modelData.key)
        }
    }
    Component {
        id: dropDown
        ChoiceDropDown {
            objectName: "choicebox_" + cell.modelData.key
            key: cell.modelData.key
            labels: cell.modelData.labels
            current: cell.now.step
            popupParent: cell.popupParent
            onPicked: (i) => cell.inserts.paramStep(cell.modelData.key, i)
            onReset: cell.inserts.paramReset(cell.modelData.key)
        }
    }
}
