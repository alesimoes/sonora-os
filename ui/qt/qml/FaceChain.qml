// SPDX-License-Identifier: GPL-3.0-or-later
//
// The signal chain printed across a console strip's header: one pill per
// stage in the order the audio passes them, chevrons between. A stage switched
// out is struck through at 45 % opacity. The list is data, so a change of
// order redraws it: [{ name: "EQ", on: true }, ...].
import QtQuick
import Sonora

Row {
    id: chain
    property var stages: []
    property color ink: "#f1efe6"
    spacing: 4

    Repeater {
        model: chain.stages
        Row {
            id: step
            required property int index
            required property var modelData
            spacing: 4
            Text {
                visible: step.index > 0
                anchors.verticalCenter: parent.verticalCenter
                text: "›"
                color: chain.ink
                font { family: Theme.fontFamily; pixelSize: 12; weight: Font.Bold }
            }
            Rectangle {
                objectName: "faceChainPill_" + step.index
                width: word.implicitWidth + 16; height: 18; radius: 9
                color: "#101213"
                opacity: step.modelData.on === false ? 0.45 : 1
                Text {
                    id: word
                    anchors.centerIn: parent
                    text: step.modelData.name
                    color: "#f1efe6"
                    font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 0.8
                           strikeout: step.modelData.on === false }
                }
            }
        }
    }
}
