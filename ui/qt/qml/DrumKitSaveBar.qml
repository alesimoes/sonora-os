// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit's name, Save and Save and load, and where kits stay.
import QtQuick
import Sonora

Item {
    id: bar
    required property var controller
    readonly property var v: controller.view
    readonly property var lb: controller.labels
    height: 24 + Theme.space1 + rights.height
    function clear() { input.text = "" }

    Text {
        id: caption
        height: 24
        verticalAlignment: Text.AlignVCenter
        text: bar.lb.name
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Rectangle {
        anchors { left: caption.right; leftMargin: Theme.space2; right: buttons.left
                  rightMargin: Theme.space2 }
        height: 24
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: input.activeFocus ? Theme.accent : Theme.borderSubtle
        TextInput {
            id: input
            objectName: "drumKitName"
            anchors { fill: parent; margins: 4 }
            clip: true
            maximumLength: 40
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            onTextEdited: bar.controller.setName(text)
        }
    }
    Row {
        id: buttons
        anchors.right: parent.right
        spacing: Theme.space1
        SButton {
            objectName: "drumKitSave"
            text: bar.v.nameTaken ? bar.lb.replace : bar.lb.save
            available: bar.v.canSave
            onClicked: bar.controller.save(bar.v.nameTaken)
        }
        SButton {
            objectName: "drumKitSaveLoad"
            text: bar.lb.saveLoad
            available: bar.v.canSave && bar.v.canLoad
            tip: bar.v.canLoad ? bar.v.target : bar.lb.noTarget
            onClicked: bar.controller.saveAndLoad()
        }
    }
    Text {
        id: rights
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        wrapMode: Text.WordWrap
        text: bar.lb.rights
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
}
