// SPDX-License-Identifier: GPL-3.0-or-later
//
// Edit > Remove Unused Tracks (ADR-0358 §5): the tracks that would go, by
// name, before any does. Return removes (undo restores them), Esc cancels.
import QtQuick
import Sonora

Rectangle {
    id: dlg
    required property var shell
    // Not read back from `visible`, which is false while a parent is hidden.
    property bool asking: false
    property var names: []
    property string argument
    objectName: "unusedTracksPanel"
    visible: asking
    width: 380
    height: col.implicitHeight + 2 * Theme.space4
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    MouseArea { anchors.fill: parent }

    function show(list, arg) {
        names = list
        argument = arg
        asking = true
        forceActiveFocus()
    }
    function accept() {
        asking = false
        shell.invokeWith("edit.remove_unused_tracks", -1, argument)
    }
    Keys.onReturnPressed: accept()
    Keys.onEnterPressed: accept()
    Keys.onEscapePressed: asking = false

    Column {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
        spacing: Theme.space3
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: "Remove these tracks? They have no clips, are not armed and have no send or automation. "
                  + "Undo restores them; no file is touched."
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        ListView {
            objectName: "unusedTracksList"
            width: parent.width
            height: Math.min(contentHeight, 240)
            clip: true
            model: dlg.names
            delegate: Text {
                required property string modelData
                width: ListView.view.width
                elide: Text.ElideRight
                text: modelData
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
        Row {
            anchors.right: parent.right
            spacing: Theme.space2
            SButton {
                objectName: "unusedTracksCancel"
                text: "Cancel"
                implicitHeight: 24
                onClicked: dlg.asking = false
            }
            SButton {
                objectName: "unusedTracksRemove"
                text: "Remove"
                implicitHeight: 24
                active: true
                onClicked: dlg.accept()
            }
        }
    }
}
