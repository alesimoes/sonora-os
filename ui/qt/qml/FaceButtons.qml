// SPDX-License-Identifier: GPL-3.0-or-later
//
// A column of black push buttons of a hardware-style faceplate, one pressed
// at a time (the pressed block sits in, three pixels deep), each with its
// legend printed beside it. `steps` says which value each button, top to
// bottom, stands for; `pressed` is a function of a button's value that says
// whether it is in, so a mode with every button in ("all buttons") is the
// owner's to say. The owner hears `picked(value, modifiers)`.
import QtQuick
import Sonora

Item {
    id: col
    property string name: ""
    property var labels: []
    property var steps: []
    property var pressed: (value) => false
    // Legends left or right of the buttons.
    property bool labelsLeft: true
    property color ink: "#2a2c2e"
    property int labelPx: 12
    // The value whose button is red (an OFF), or -1.
    property int redValue: -1
    readonly property int blockW: 24
    readonly property int blockH: 27
    signal picked(int value, int modifiers)

    objectName: "faceButtons_" + name
    width: blockW + 34
    height: labels.length * (blockH + 1)

    Repeater {
        model: col.labels.length
        Item {
            id: row
            required property int index
            readonly property int value: col.steps[index]
            readonly property bool held: col.pressed(value)
            y: index * (col.blockH + 1)
            width: col.width
            height: col.blockH
            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: col.labelsLeft ? 0 : col.blockW + 8
                width: col.labelsLeft ? col.width - col.blockW - 8 : implicitWidth
                horizontalAlignment: col.labelsLeft ? Text.AlignRight : Text.AlignLeft
                text: col.labels[row.index]
                color: col.ink
                font { family: Theme.fontFamily; pixelSize: col.labelPx; weight: Font.Bold; letterSpacing: 0.8 }
            }
            // The recess the block travels in.
            Rectangle {
                x: col.labelsLeft ? col.width - col.blockW : 0
                width: col.blockW; height: col.blockH
                radius: 2
                color: "#050505"
            }
            Rectangle {
                id: block
                objectName: "faceButton_" + col.name + "_" + row.value
                x: (col.labelsLeft ? col.width - col.blockW : 0) + (row.held ? 3 : 0)
                y: row.held ? 2 : 0
                width: col.blockW - (row.held ? 3 : 0)
                height: col.blockH - (row.held ? 2 : 0)
                radius: 2
                border.color: "#000000"
                readonly property bool red: row.value === col.redValue
                gradient: Gradient {
                    GradientStop { position: 0.0; color: block.red ? (row.held ? "#8f241f" : "#c9382f") : (row.held ? "#101011" : "#2f3032") }
                    GradientStop { position: 1.0; color: block.red ? (row.held ? "#6f1a16" : "#a52a23") : (row.held ? "#060606" : "#161617") }
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: (m) => col.picked(row.value, m.modifiers)
                }
            }
        }
    }
}
