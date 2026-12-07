// SPDX-License-Identifier: GPL-3.0-or-later
//
// Session Trash (ADR-0358): the batches, newest first, each with Restore; and
// Empty Trash, which asks its own question because it is the one step that
// deletes. In that question Return cancels: deleting takes a deliberate
// click or the D key.
import QtQuick
import Sonora

Item {
    id: dlg
    required property var trash
    required property var shell
    readonly property bool asking: trash.confirmText.length > 0
    readonly property bool canAct: !trash.busy && !shell.recording
    objectName: "sessionTrashDialog"

    Rectangle {
        objectName: "sessionTrashBox"
        anchors.centerIn: parent
        width: Math.min(620, parent.width - 2 * Theme.space4)
        height: Math.min(440, parent.height - 2 * Theme.space4)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong

        Column {
            id: top
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space2
            Text {
                text: dlg.asking ? "Empty Trash" : "Session Trash"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Text {
                objectName: "sessionTrashRefusal"
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.Wrap
                text: dlg.trash.refusal
                color: Theme.alarm
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            }
            Text {
                objectName: "sessionTrashTotal"
                width: parent.width
                wrapMode: Text.Wrap
                text: dlg.asking ? dlg.trash.confirmText : dlg.trash.totalText
                color: dlg.asking ? Theme.alarm : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: dlg.asking ? Theme.textBody : Theme.textSmall }
            }
        }

        ListView {
            id: list
            objectName: "sessionTrashList"
            anchors { left: parent.left; right: parent.right; top: top.bottom; bottom: buttons.top; margins: Theme.space4 }
            clip: true
            spacing: Theme.space1
            model: dlg.trash.batches
            currentIndex: 0
            keyNavigationEnabled: true
            focus: true
            // Later: the layer may still be hidden while the dialog is built.
            Component.onCompleted: Qt.callLater(list.forceActiveFocus)
            Keys.onEscapePressed: if (dlg.asking) dlg.trash.cancelEmpty(); else dlg.trash.close()
            Keys.onReturnPressed: dlg.trash.cancelEmpty()
            Keys.onEnterPressed: dlg.trash.cancelEmpty()
            Keys.onPressed: (e) => {
                if (e.key === Qt.Key_D && dlg.asking) { dlg.trash.confirmEmpty(); e.accepted = true }
                else if (e.key === Qt.Key_R && !dlg.asking && currentItem && dlg.canAct) {
                    dlg.trash.restore(currentItem.batch); e.accepted = true
                }
            }
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property string batch: modelData.name
                width: ListView.view.width
                height: 30
                radius: Theme.radiusSmall
                color: ListView.isCurrentItem ? Theme.hover : Theme.raised
                Text {
                    anchors { left: parent.left; leftMargin: Theme.space2; right: restore.left; verticalCenter: parent.verticalCenter }
                    elide: Text.ElideRight
                    text: row.modelData.whenText + "   " + row.modelData.filesText + ", " + row.modelData.sizeText
                          + "   " + row.modelData.name
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                SButton {
                    id: restore
                    objectName: "sessionTrashRestore"
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: "Restore"
                    implicitHeight: 22
                    available: dlg.canAct && !dlg.asking
                    onClicked: if (dlg.canAct && !dlg.asking) dlg.trash.restore(row.batch)
                }
            }
        }

        Row {
            id: buttons
            anchors { right: parent.right; bottom: parent.bottom; margins: Theme.space4 }
            spacing: Theme.space2
            SButton {
                objectName: "sessionTrashClose"
                visible: !dlg.asking
                text: "Close"
                implicitHeight: 24
                onClicked: dlg.trash.close()
            }
            SButton {
                objectName: "sessionTrashEmpty"
                visible: !dlg.asking
                text: "Empty Trash…"
                implicitHeight: 24
                available: dlg.canAct && list.count > 0
                onClicked: if (dlg.canAct) { dlg.trash.askEmpty(); list.forceActiveFocus() }
            }
            SButton {
                objectName: "sessionTrashKeep"
                visible: dlg.asking
                text: "Cancel"
                implicitHeight: 24
                active: true
                onClicked: dlg.trash.cancelEmpty()
            }
            SButton {
                objectName: "sessionTrashDelete"
                visible: dlg.asking
                text: "Delete Permanently"
                implicitHeight: 24
                onClicked: dlg.trash.confirmEmpty()
            }
        }
    }
}
