// SPDX-License-Identifier: GPL-3.0-or-later
//
// One Start or End of a memory location: a click opens the reading for
// typing, Return or Enter gives it to the window, Escape or a click elsewhere
// leaves it as it was. While it is open the keys are the field's, not the
// profile's (ShellModel::setTextEntry): Delete must not remove the marker.
import QtQuick
import Sonora

Item {
    id: field
    required property ShellModel shell
    property string text
    signal entered(string text)
    height: 18

    function begin() {
        input.text = field.text
        input.visible = true
        input.forceActiveFocus()
        input.selectAll()
    }
    function finish() {
        input.visible = false
        input.focus = false
        field.shell.setTextEntry(false)
    }

    Text {
        visible: !input.visible
        anchors.fill: parent
        verticalAlignment: Text.AlignVCenter
        text: field.text.length > 0 ? field.text : "—"
        elide: Text.ElideRight
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
    }
    MouseArea {
        anchors.fill: parent
        enabled: !input.visible
        cursorShape: Qt.IBeamCursor
        onClicked: field.begin()
    }
    TextInput {
        id: input
        objectName: "markerTimeInput"
        visible: false
        anchors.fill: parent
        verticalAlignment: TextInput.AlignVCenter
        clip: true
        color: Theme.text
        selectionColor: Theme.selectionFill
        selectedTextColor: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        onActiveFocusChanged: {
            if (activeFocus) field.shell.setTextEntry(true)
            else if (visible) field.finish()
        }
        // Closed first: the answer rebuilds the row this field is in.
        function commit() {
            const typed = input.text
            field.finish()
            field.entered(typed)
        }
        Keys.onReturnPressed: commit()
        Keys.onEnterPressed: commit()
        Keys.onEscapePressed: field.finish()
    }
}
