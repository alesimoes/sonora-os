// SPDX-License-Identifier: GPL-3.0-or-later
//
// Session Key (ADR-0247): the key the music is in, typed. Asked for by
// session.key with no text (the Edit menu), offering the key in force.
// Setting it moves every AS Tuner's Key and Scale to it. Return sends
// the command; a refusal keeps the dialog open and says why inside it.
import QtQuick
import Sonora

Item {
    id: keyDialog
    property var shell: null
    property string problem: ""
    visible: false
    anchors.fill: parent
    z: 9

    function show(current) {
        problem = ""
        keyInput.text = current
        visible = true
        keyInput.forceActiveFocus()
        keyInput.selectAll()
    }
    function close() {
        visible = false
        keyInput.focus = false
        if (shell) shell.setTextEntry(false)
    }
    function accept() {
        // An empty text would ask again: "none" is how the key is cleared.
        const text = keyInput.text.trim().length > 0 ? keyInput.text : "none"
        if (shell.invokeWith("session.key", -1, text)) close()
        else problem = shell.statusText
    }

    MouseArea {
        anchors.fill: parent
        onClicked: keyDialog.close()
    }
    Rectangle {
        objectName: "sessionKeyPanel"
        z: 10
        anchors.centerIn: parent
        width: 360
        height: keyColumn.implicitHeight + 2 * Theme.space4
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Column {
            id: keyColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space2

            Text {
                text: "Session Key"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Rectangle {
                width: parent.width
                height: 26
                radius: Theme.radiusSmall
                color: Theme.window
                border.color: keyInput.activeFocus ? Theme.accent : Theme.borderStrong
                TextInput {
                    id: keyInput
                    objectName: "sessionKeyInput"
                    anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: Theme.text
                    selectionColor: Theme.selectionFill
                    selectedTextColor: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    onActiveFocusChanged: if (keyDialog.shell) keyDialog.shell.setTextEntry(activeFocus)
                    onTextEdited: keyDialog.problem = ""
                    Keys.onEscapePressed: keyDialog.close()
                    Keys.onReturnPressed: keyDialog.accept()
                    Keys.onEnterPressed: keyDialog.accept()
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "A minor, Bb major, F#m.  none clears it.  Every AS Tuner's Key " +
                      "and Scale move to it; a tuner set by hand afterwards keeps its own."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                objectName: "sessionKeyProblem"
                visible: keyDialog.problem.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                text: keyDialog.problem
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                anchors.right: parent.right
                spacing: Theme.space2
                SButton {
                    objectName: "sessionKeyCancel"
                    text: "Cancel"
                    implicitHeight: 24
                    onClicked: keyDialog.close()
                }
                SButton {
                    objectName: "sessionKeyOk"
                    primary: true
                    text: "Apply"
                    implicitHeight: 24
                    onClicked: keyDialog.accept()
                }
            }
        }
    }
}
