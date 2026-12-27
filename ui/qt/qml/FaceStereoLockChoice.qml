// SPDX-License-Identifier: GPL-3.0-or-later
//
// A row of named positions on AS Stereo Lock's panel (MONITOR, COMPRESS):
// every choice is printed, the one in force is lit. Left and Right step it,
// Alt-click is the default.
import QtQuick
import Sonora

Item {
    id: row
    required property FaceBridge face
    required property string param
    property var words: []
    property color ink: "#efe6c8"
    readonly property int step: face.now(param).step

    objectName: "stereoLockChoice_" + param
    width: 232; height: 24
    visible: face.has(param)
    activeFocusOnTab: true
    Keys.onLeftPressed: if (step > 0) face.pick(param, step - 1)
    Keys.onRightPressed: if (step < words.length - 1) face.pick(param, step + 1)
    Accessible.role: Accessible.ComboBox
    Accessible.name: face.spec(param).name
    Accessible.description: face.now(param).text

    Rectangle {
        anchors.fill: parent
        radius: 4
        color: "#171b1e"
        border.color: row.activeFocus ? "#3fd0c4" : "#27323a"
        border.width: row.activeFocus ? 2 : 1
    }
    Repeater {
        model: row.words
        Rectangle {
            id: cell
            required property int index
            required property string modelData
            readonly property bool on: index === row.step
            x: 2 + index * (row.width - 4) / row.words.length; y: 2
            width: (row.width - 4) / row.words.length; height: row.height - 4
            radius: 3
            color: on ? "#3fd0c4" : "transparent"
            Text {
                anchors.centerIn: parent
                text: cell.modelData
                color: cell.on ? "#10161a" : row.ink
                font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold }
            }
            MouseArea {
                objectName: "stereoLockChoiceArea_" + row.param + "_" + cell.index
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: (m) => {
                    row.forceActiveFocus()
                    if (m.modifiers & Qt.AltModifier) row.face.reset(row.param)
                    else row.face.pick(row.param, cell.index)
                }
            }
        }
    }
    HoverHandler { id: over }
    Tip {
        scale: 1 / row.face.drawScale
        transformOrigin: Item.Top
        text: row.face.spec(row.param).name + ": " + row.face.now(row.param).text + "\n" + row.face.help(row.param)
        shown: over.hovered
        delay: 600
    }
}
