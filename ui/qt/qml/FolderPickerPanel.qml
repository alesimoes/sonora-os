// SPDX-License-Identifier: GPL-3.0-or-later
//
// The record folder's chooser in Preferences (ADR-0204 amendment of
// 2026-11-15): the appliance has no desktop dialog, so it draws its own.
// Places on top, the folder's subfolders below; "Use this folder" hands the
// folder to `chosen`, and the engine says whether it can record there.
import QtQuick
import Sonora

Rectangle {
    id: panel
    // A FolderPicker (ui/qt/src/folder_picker.h).
    property var picker: null
    signal chosen(string folder)

    visible: picker !== null && picker.shown
    height: visible ? body.implicitHeight + 2 * Theme.space2 : 0
    radius: Theme.radiusSmall
    color: Theme.window
    border.color: Theme.borderSubtle

    Column {
        id: body
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
        spacing: Theme.space1

        Row {
            spacing: Theme.space1
            SButton {
                objectName: "folderPickerUp"
                text: "Up"; implicitWidth: 40; implicitHeight: 22
                onClicked: panel.picker.up()
            }
            Repeater {
                model: panel.picker ? panel.picker.places : []
                SButton {
                    required property var modelData
                    objectName: "folderPickerPlace_" + modelData.name
                    text: modelData.name
                    implicitHeight: 22
                    onClicked: panel.picker.go(modelData.path)
                }
            }
        }
        Text {
            objectName: "folderPickerFolder"
            width: parent.width
            text: panel.picker ? panel.picker.folder : ""
            elide: Text.ElideMiddle
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
        ListView {
            id: list
            objectName: "folderPickerList"
            width: parent.width
            height: 120
            clip: true
            model: panel.picker ? panel.picker.folders : []
            delegate: Rectangle {
                id: entry
                required property string modelData
                objectName: "folderPickerEntry_" + entry.modelData
                width: list.width
                height: 20
                color: hover.containsMouse ? Theme.hover : "transparent"
                Text {
                    anchors { left: parent.left; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    text: entry.modelData + "/"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                MouseArea {
                    id: hover
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: panel.picker.enter(entry.modelData)
                }
            }
            Text {
                anchors.centerIn: parent
                visible: list.count === 0
                text: "No folders here"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
        Row {
            spacing: Theme.space1
            SButton {
                objectName: "folderPickerUse"
                text: "Use this folder"; implicitHeight: 22
                onClicked: {
                    const folder = panel.picker.folder
                    panel.picker.hide()
                    panel.chosen(folder)
                }
            }
            SButton {
                objectName: "folderPickerCancel"
                text: "Cancel"; implicitHeight: 22
                onClicked: panel.picker.hide()
            }
        }
    }
}
