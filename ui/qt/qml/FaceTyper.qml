// SPDX-License-Identifier: GPL-3.0-or-later
//
// The field a value is typed into on a hardware-style faceplate, opened by
// a double-click on a knob: the knob's value with its unit, selected. Return
// sets it through the model (InsertModel.paramSetText, the same reading as
// the generic panel's readout); text the model cannot read leaves the field
// open, marked, to correct; Escape or a click elsewhere leaves the value as
// it was. Drawn at the size of the application's text, not the panel's.
import QtQuick
import Sonora

Rectangle {
    id: typer
    required property FaceBridge face
    property string param
    property bool bad: false

    function begin() {
        bad = false
        input.text = face.now(param).text
        visible = true
        input.forceActiveFocus()
        input.selectAll()
    }
    function finish() {
        visible = false
        input.focus = false
    }

    objectName: "faceTyper_" + param
    visible: false
    z: 200
    scale: 1 / face.drawScale
    width: Math.max(72, input.implicitWidth + 2 * Theme.space2)
    height: 22
    radius: Theme.radiusSmall
    color: Theme.window
    border.color: bad ? Theme.alarm : Theme.accent

    TextInput {
        id: input
        objectName: "faceTyperInput_" + typer.param
        anchors { fill: parent; leftMargin: Theme.space1; rightMargin: Theme.space1 }
        horizontalAlignment: TextInput.AlignHCenter
        verticalAlignment: TextInput.AlignVCenter
        color: Theme.text
        selectionColor: Theme.selectionFill
        selectedTextColor: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        onActiveFocusChanged: {
            if (typer.face.shell !== null) typer.face.shell.setTextEntry(activeFocus)
            if (!activeFocus) typer.visible = false
        }
        Keys.onEscapePressed: typer.finish()
        Keys.onReturnPressed: typer.commit()
        Keys.onEnterPressed: typer.commit()
    }
    function commit() {
        if (face.inserts.paramSetText(param, input.text) === true) finish()
        else bad = true
    }
}
