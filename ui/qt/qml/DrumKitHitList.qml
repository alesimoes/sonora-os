// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hit files listed for one drum of the kit.
import QtQuick
import Sonora

Item {
    id: hl
    required property var controller
    required property string drum
    required property string label
    required property var rows
    readonly property var lb: controller.labels

    Text {
        id: head
        text: hl.label + "  " + hl.rows.length
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
    Text {
        anchors { left: head.right; leftMargin: Theme.space3; baseline: head.baseline }
        visible: hl.rows.length === 0
        text: hl.lb.filesEmpty
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    ListView {
        id: list
        objectName: "drumKitHits_" + hl.drum
        anchors { top: head.bottom; topMargin: Theme.space1; left: parent.left; right: parent.right
                  bottom: parent.bottom }
        clip: true
        spacing: 2
        model: hl.rows
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            width: list.width
            height: 28
            radius: Theme.radiusSmall
            color: Theme.sunken
            Text {
                anchors { left: parent.left; leftMargin: Theme.space2; right: actions.left
                          rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                elide: Text.ElideMiddle
                text: row.modelData.name
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                id: actions
                anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                SButton {
                    text: hl.lb.play
                    onClicked: hl.controller.playFile(row.modelData.path)
                }
                SButton {
                    text: hl.lb.remove
                    onClicked: hl.controller.removeHit(hl.drum, row.index)
                }
            }
        }
    }
}
