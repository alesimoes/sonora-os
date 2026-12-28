// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kits kept on this computer, by name, with no file chooser. Used by the
// Drum Kit Maker and fit for the AS Drum Trigger panel: set `controller` (the
// context property `drumKits`); a panel passes `track` and `slot` so Load goes
// to its own insert. `manage` adds Delete, which asks first.
import QtQuick
import Sonora

ListView {
    id: list
    required property var controller
    property int track: -1
    property int slot: -1
    property bool manage: false
    readonly property var lb: controller.labels
    readonly property bool canLoad: track >= 0 || controller.view.canLoad === true
    property string asking: ""
    objectName: "drumKitList"
    clip: true
    spacing: 2
    model: controller.kits

    Text {
        anchors.centerIn: parent
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        visible: list.count === 0
        text: list.lb.kitsEmpty
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    delegate: Rectangle {
        id: row
        required property var modelData
        width: list.width
        height: 40
        radius: Theme.radiusSmall
        color: Theme.sunken
        Column {
            anchors { left: parent.left; leftMargin: Theme.space2; right: buttons.left
                      rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: row.modelData.name
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: row.modelData.problem.length > 0 ? row.modelData.problem : row.modelData.detail
                color: row.modelData.problem.length > 0 ? Theme.caution : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }
        Row {
            id: buttons
            anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
            spacing: Theme.space1
            Repeater {
                model: list.controller.drums
                SButton {
                    id: listen
                    required property var modelData
                    visible: row.modelData.drums.indexOf(modelData.key) >= 0
                    text: modelData.label
                    tip: list.lb.play
                    onClicked: list.controller.playKit(row.modelData.path, listen.modelData.key)
                }
            }
            SButton {
                objectName: "drumKitLoad"
                text: list.lb.load
                available: list.canLoad && row.modelData.problem.length === 0
                tip: list.canLoad ? "" : list.lb.noTarget
                onClicked: list.track >= 0
                           ? list.controller.loadKitInto(list.track, list.slot, row.modelData.path)
                           : list.controller.loadKit(row.modelData.path)
            }
            SButton {
                objectName: "drumKitDelete"
                visible: list.manage && row.modelData.userKit
                text: list.asking === row.modelData.path ? list.lb.confirmErase : list.lb.erase
                onClicked: {
                    if (list.asking !== row.modelData.path) { list.asking = row.modelData.path; return }
                    list.asking = ""
                    list.controller.deleteKit(row.modelData.path)
                }
            }
        }
    }
}
