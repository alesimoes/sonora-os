// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Drum Kit Maker's file list (the appliance has no desktop dialog). With
// `choosing` a file has one button, Choose file; else Play and add to one of the kit's
// drums.
import QtQuick
import Sonora

Item {
    id: br
    required property var controller
    property bool choosing: false
    signal chosen(string path)
    readonly property var lb: controller.labels
    readonly property var b: controller.browser

    Flow {
        id: places
        width: parent.width
        spacing: Theme.space1
        SButton {
            objectName: "drumKitUp"
            text: br.lb.up
            onClicked: br.controller.up()
        }
        Repeater {
            model: br.b.places
            SButton {
                required property var modelData
                text: modelData.name
                onClicked: br.controller.go(modelData.path)
            }
        }
    }
    Text {
        id: folder
        anchors { top: places.bottom; topMargin: Theme.space1 }
        width: parent.width
        elide: Text.ElideMiddle
        text: br.b.folder
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    ListView {
        id: list
        objectName: "drumKitFiles"
        anchors { top: folder.bottom; topMargin: Theme.space1; left: parent.left; right: parent.right
                  bottom: parent.bottom }
        clip: true
        spacing: 2
        model: br.b.entries
        delegate: Rectangle {
            id: row
            required property var modelData
            width: list.width
            height: 28
            radius: Theme.radiusSmall
            color: modelData.folder && over.containsMouse ? Theme.hover : Theme.sunken
            MouseArea {
                id: over
                anchors.fill: parent
                enabled: row.modelData.folder
                hoverEnabled: true
                onClicked: br.controller.go(row.modelData.path)
            }
            Text {
                anchors { left: parent.left; leftMargin: Theme.space2; right: actions.left
                          rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                elide: Text.ElideMiddle
                text: row.modelData.name + (row.modelData.folder ? "/" : "")
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                id: actions
                visible: !row.modelData.folder
                width: visible ? implicitWidth : 0
                anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                SButton {
                    text: br.lb.play
                    onClicked: br.controller.playFile(row.modelData.path)
                }
                Repeater {
                    model: br.controller.drums
                    SButton {
                        required property var modelData
                        objectName: "drumKitAdd_" + modelData.key
                        visible: !br.choosing
                        text: modelData.add
                        tip: modelData.label
                        onClicked: br.controller.addHit(row.modelData.path, modelData.key)
                    }
                }
                SButton {
                    visible: br.choosing
                    text: br.lb.chooseFile
                    onClicked: br.chosen(row.modelData.path)
                }
            }
        }
    }
}
