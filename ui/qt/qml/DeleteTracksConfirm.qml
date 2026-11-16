// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track > Delete on tracks that hold clips (ADR-0272): "Delete 3 tracks and
// their 12 clips? Undo restores them." Return deletes, Esc cancels. Delete
// sends track.delete again with the argument "confirmed", so the keyboard
// shortcut and the menu take the same path. A held panel, not the status line.
import QtQuick
import Sonora

Rectangle {
    id: dlg
    required property ShellModel shell
    property int track: -1
    property string prompt

    visible: false
    focus: visible
    width: 380
    height: col.implicitHeight + 2 * Theme.space4
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    MouseArea { anchors.fill: parent }

    function show(row, text) {
        track = row
        prompt = text
        visible = true
        // Keys reach the panel only while the shell's key profile stands aside.
        shell.setTextEntry(true)
        forceActiveFocus()
    }
    function close() {
        visible = false
        shell.setTextEntry(false)
    }
    function accept() {
        close()
        shell.invokeWith("track.delete", track, "confirmed")
    }
    Keys.onReturnPressed: accept()
    Keys.onEnterPressed: accept()
    Keys.onEscapePressed: close()

    Column {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
        spacing: Theme.space3
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: dlg.prompt
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Row {
            anchors.right: parent.right
            spacing: Theme.space2
            SButton {
                objectName: "deleteTracksCancel"
                text: "Cancel"
                implicitHeight: 24
                onClicked: dlg.close()
            }
            SButton {
                objectName: "deleteTracksConfirm"
                text: "Delete"
                implicitHeight: 24
                active: true
                onClicked: dlg.accept()
            }
        }
    }
}
