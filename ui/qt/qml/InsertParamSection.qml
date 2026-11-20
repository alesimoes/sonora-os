// SPDX-License-Identifier: GPL-3.0-or-later
//
// One named group of an insert's controls, drawn from the plug-in's catalog
// entry: a heading and a grid of cells, each a knob, a fader, a switch or a
// row of choices (see InsertPanel).
import QtQuick
import Sonora

Column {
    id: section
    required property var modelData
    required property var inserts
    // As many knob cells as fit, sharing the width evenly.
    readonly property int columns: Math.max(1, Math.floor(width / 84))
    readonly property real cell: Math.floor(width / columns)
    objectName: "section_" + modelData.name
    spacing: 0
    Text {
        visible: section.modelData.name.length > 0
        width: parent.width
        height: visible ? implicitHeight + Theme.space1 : 0
        text: section.modelData.name.toUpperCase()
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Rectangle {
        visible: section.modelData.name.length > 0
        width: parent.width
        height: visible ? 1 : 0
        color: Theme.borderSubtle
    }
    Flow {
        id: grid
        width: section.width
        spacing: 0
        Repeater {
            model: section.modelData.params
            Item {
                id: paramCell
                required property var modelData
                objectName: "param_" + modelData.key
                readonly property string control: modelData.control
                readonly property bool row: control === "choices"
                readonly property var now: section.inserts !== null
                                           && section.inserts.panelValues[modelData.key] !== undefined
                                           ? section.inserts.panelValues[modelData.key]
                                           : ({ text: "", position: 0, step: -1 })
                width: row ? grid.width : section.cell
                height: row ? 36 : 108

                Text {
                    id: cellName
                    visible: !paramCell.row
                    anchors { top: parent.top; topMargin: Theme.space1; horizontalCenter: parent.horizontalCenter }
                    width: parent.width - Theme.space1
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: paramCell.modelData.name
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }

                Knob {
                    objectName: "knob_" + paramCell.modelData.key
                    visible: paramCell.control === "knob"
                    anchors { top: cellName.bottom; topMargin: 6; horizontalCenter: parent.horizontalCenter }
                    position: paramCell.now.position
                    origin: paramCell.modelData.origin
                    defaultPosition: paramCell.modelData.defaultPosition
                    laneActive: paramCell.modelData.automated === true
                    onBegin: section.inserts.paramBegin()
                    onMoved: (p) => section.inserts.paramPosition(paramCell.modelData.key, p)
                    onEnd: section.inserts.paramEnd()
                    onReset: section.inserts.paramReset(paramCell.modelData.key)
                }

                Fader {
                    objectName: "fader_" + paramCell.modelData.key
                    visible: paramCell.control === "fader"
                    anchors { top: cellName.bottom; topMargin: 0; horizontalCenter: parent.horizontalCenter }
                    travel: 56
                    position: paramCell.now.position
                    origin: paramCell.modelData.origin
                    defaultPosition: paramCell.modelData.defaultPosition
                    onBegin: section.inserts.paramBegin()
                    onMoved: (p) => section.inserts.paramPosition(paramCell.modelData.key, p)
                    onEnd: section.inserts.paramEnd()
                    onReset: section.inserts.paramReset(paramCell.modelData.key)
                }

                // A switch: lit when on, a click flips it.
                SButton {
                    objectName: "toggle_" + paramCell.modelData.key
                    visible: paramCell.control === "toggle"
                    anchors { verticalCenter: parent.verticalCenter; verticalCenterOffset: 4
                              horizontalCenter: parent.horizontalCenter }
                    implicitWidth: Math.max(52, implicitHeight)
                    implicitHeight: 26
                    text: paramCell.now.text
                    active: paramCell.now.step === 1
                    onClicked: (m) => {
                        if (m.modifiers & Qt.AltModifier)
                            section.inserts.paramReset(paramCell.modelData.key)
                        else
                            section.inserts.paramStep(paramCell.modelData.key, paramCell.now.step === 1 ? 0 : 1)
                    }
                }

                // The value, with its unit, under a knob or a fader.
                Text {
                    visible: paramCell.control === "knob" || paramCell.control === "fader"
                    anchors { bottom: parent.bottom; bottomMargin: Theme.space1; horizontalCenter: parent.horizontalCenter }
                    width: parent.width - Theme.space1
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: paramCell.now.text
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }

                // A few choices: all of them in view, one lit.
                Text {
                    id: rowName
                    visible: paramCell.row
                    anchors { left: parent.left; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    width: 104
                    elide: Text.ElideRight
                    text: paramCell.modelData.name
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Flow {
                    visible: paramCell.row
                    anchors { left: rowName.right; leftMargin: Theme.space2; right: parent.right
                              verticalCenter: parent.verticalCenter }
                    spacing: 2
                    Repeater {
                        model: paramCell.row ? paramCell.modelData.labels : []
                        SButton {
                            required property int index
                            required property string modelData
                            objectName: "choice_" + paramCell.modelData.key + "_" + index
                            text: modelData
                            implicitHeight: 24
                            fontPx: Theme.textCaption
                            active: paramCell.now.step === index
                            onClicked: (m) => {
                                if (m.modifiers & Qt.AltModifier)
                                    section.inserts.paramReset(paramCell.modelData.key)
                                else
                                    section.inserts.paramStep(paramCell.modelData.key, index)
                            }
                        }
                    }
                }
            }
        }
    }
}
