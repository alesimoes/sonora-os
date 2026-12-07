// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove Unused Audio (ADR-0358): every file with its kind, size and date, all
// ticked, and the total, before anything moves. By keyboard: Up/Down choose,
// Space ticks, A ticks all, N none, Return moves to the session trash, Escape
// cancels. Nothing here deletes.
import QtQuick
import Sonora

Item {
    id: dlg
    required property var media
    required property var shell
    readonly property bool canMove: !media.busy && media.tickedCount > 0 && !shell.recording
    objectName: "unusedMediaDialog"

    Rectangle {
        objectName: "unusedMediaBox"
        anchors.centerIn: parent
        width: Math.min(760, parent.width - 2 * Theme.space4)
        height: Math.min(520, parent.height - 2 * Theme.space4)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong

        Column {
            id: top
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space2
            Text {
                text: "Remove Unused Audio"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "Files not referenced by any playlist, comp, undo step or session file in this folder."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                objectName: "unusedMediaRefusal"
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.Wrap
                text: dlg.media.refusal
                color: Theme.alarm
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            }
            Text {
                objectName: "unusedMediaResult"
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.Wrap
                text: dlg.media.result.length > 0 ? dlg.media.result : dlg.media.status
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }

        ListView {
            id: list
            objectName: "unusedMediaList"
            anchors { left: parent.left; right: parent.right; top: top.bottom; bottom: bottom.top; margins: Theme.space4 }
            clip: true
            model: dlg.media.rows
            currentIndex: 0
            keyNavigationEnabled: true
            focus: true
            // Later: the layer may still be hidden while the dialog is built.
            Component.onCompleted: Qt.callLater(list.forceActiveFocus)
            Keys.onSpacePressed: dlg.media.toggle(currentIndex)
            Keys.onReturnPressed: if (dlg.canMove) dlg.media.moveTicked()
            Keys.onEnterPressed: if (dlg.canMove) dlg.media.moveTicked()
            Keys.onEscapePressed: dlg.media.close()
            Keys.onPressed: (e) => {
                if (e.key === Qt.Key_A) { dlg.media.setAll(true); e.accepted = true }
                else if (e.key === Qt.Key_N) { dlg.media.setAll(false); e.accepted = true }
            }
            delegate: Rectangle {
                id: row
                required property int index
                required property string path
                required property string kind
                required property string sizeText
                required property string dateText
                required property bool ticked
                width: ListView.view.width
                height: 24
                color: ListView.isCurrentItem ? Theme.hover : "transparent"
                Rectangle {
                    id: box
                    anchors { left: parent.left; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    width: 14
                    height: 14
                    radius: Theme.radiusSmall
                    color: Theme.raised
                    border.color: Theme.borderStrong
                    Rectangle { anchors { fill: parent; margins: 3 } visible: row.ticked; color: Theme.text }
                }
                Text {
                    anchors { left: box.right; leftMargin: Theme.space2; right: kindText.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    elide: Text.ElideMiddle
                    text: row.path
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    id: kindText
                    anchors { right: size.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    width: 60
                    text: row.kind
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    id: size
                    anchors { right: date.left; rightMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                    width: 70
                    horizontalAlignment: Text.AlignRight
                    text: row.sizeText
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    id: date
                    anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    text: row.dateText
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: { list.currentIndex = row.index; dlg.media.toggle(row.index); list.forceActiveFocus() }
                }
            }
        }

        Column {
            id: bottom
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Theme.space4 }
            spacing: Theme.space2
            Text {
                objectName: "unusedMediaTotal"
                width: parent.width
                visible: text.length > 0
                text: dlg.media.totalText
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            Text {
                objectName: "unusedMediaOverflow"
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.Wrap
                text: dlg.media.overflowText
                color: Theme.alarm
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: dlg.shell.recording ? "Not while recording: stop first."
                      : "Moving to the session trash frees no disk space; Empty Trash does."
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
            Row {
                anchors.right: parent.right
                spacing: Theme.space2
                SButton {
                    objectName: "unusedMediaRescan"
                    text: "Scan Again"
                    implicitHeight: 24
                    available: !dlg.media.busy
                    onClicked: if (!dlg.media.busy) dlg.media.rescan()
                }
                SButton {
                    objectName: "unusedMediaOpenTrash"
                    text: "Session Trash…"
                    implicitHeight: 24
                    onClicked: dlg.shell.invoke("window.session_trash", -1)
                }
                SButton {
                    objectName: "unusedMediaCancel"
                    text: dlg.media.result.length > 0 ? "Close" : "Cancel"
                    implicitHeight: 24
                    onClicked: dlg.media.close()
                }
                SButton {
                    objectName: "unusedMediaMove"
                    text: "Move to Session Trash"
                    implicitHeight: 24
                    active: dlg.canMove
                    available: dlg.canMove
                    onClicked: if (dlg.canMove) dlg.media.moveTicked()
                }
            }
        }
    }
}
