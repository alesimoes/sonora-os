// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sample Edit panel of the Edit window (ADR-0096; out of EditWindow.qml).
// Under the timeline while it shows samples: the engine's sample.* edits
// on the range, each the command its key sends. A button is live only
// while the range lies inside one clip, the one thing every verb needs;
// the reason is written beside them rather than left for a click to find.
// A refusal from the engine is a held notice (ShellModel), not this bar.
// It reads the window (`edit`) and owns no state of its own.
import QtQuick
import Sonora

Rectangle {
    required property Item edit
    id: samplePanel
    objectName: "samplePanel"
    // Set, not bound: the bar's height resizes the timeline, the timeline
    // tells the session its new viewport, and that notifies the very property
    // this would be bound to (a binding loop at every change of zoom level).
    // An assignment of the value it already has changes nothing and ends there.
    property bool shown: false
    function readShown() { shown = edit.session.sampleView }
    Component.onCompleted: readShown()
    Connections {
        target: samplePanel.edit.session
        function onViewChanged() { samplePanel.readShown() }
    }
    visible: shown
    height: visible ? Theme.toolbarHeight : 0
    color: Theme.panel
    Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top } height: 1; color: Theme.borderSubtle }

    // trackRows is read so a clip moved under the range re-asks: it
    // changes with every revision, sampleEditable with the selection.
    readonly property bool editable: { void edit.session.trackRows; return edit.session.sampleEditable }

    function run(command, withLevel) {
        if (!editable) return
        if (withLevel) edit.shell.invokeWith(command, -1, levelInput.text)
        else edit.shell.invoke(command, -1)
    }

    Row {
        id: sampleRow
        anchors { left: parent.left; leftMargin: Theme.space4; verticalCenter: parent.verticalCenter }
        spacing: Theme.space2

        Text {
            anchors.verticalCenter: parent.verticalCenter
            rightPadding: Theme.space2
            text: "SAMPLE EDIT"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; letterSpacing: 0.6 }
        }
        Repeater {
            model: [["Repair", "sample.repair"], ["Silence", "sample.silence"],
                    ["Reverse", "sample.reverse"], ["Invert", "sample.invert"],
                    ["Fade In", "sample.fade_in"], ["Fade Out", "sample.fade_out"]]
            SButton {
                required property var modelData
                objectName: "sample_" + modelData[1].slice(7)
                text: modelData[0]
                implicitWidth: 62
                enabled: samplePanel.editable
                available: samplePanel.editable
                onClicked: samplePanel.run(modelData[1], false)
            }
        }
        Rectangle { width: 1; height: 20; anchors.verticalCenter: parent.verticalCenter; color: Theme.borderSubtle }
        // The level Gain changes by and Normalize brings the peak to.
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 64; height: 24
            radius: Theme.radiusSmall
            color: Theme.window
            border.color: levelInput.activeFocus ? Theme.accent : Theme.borderSubtle
            opacity: samplePanel.editable ? 1.0 : 0.45
            TextInput {
                id: levelInput
                objectName: "sampleLevelInput"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: 22 }
                verticalAlignment: TextInput.AlignVCenter
                horizontalAlignment: TextInput.AlignRight
                clip: true
                enabled: samplePanel.editable
                text: "-3"
                color: Theme.text
                selectionColor: Theme.selectionFill
                selectedTextColor: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                // Typing "-3" must not reach the key map and nudge a clip.
                onActiveFocusChanged: edit.shell.setTextEntry(activeFocus)
                Keys.onEscapePressed: focus = false
            }
            Text {
                anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                text: "dB"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }
        Repeater {
            model: [["Gain", "sample.gain"], ["Normalize", "sample.normalize"]]
            SButton {
                required property var modelData
                objectName: "sample_" + modelData[1].slice(7)
                text: modelData[0]
                implicitWidth: 72
                enabled: samplePanel.editable
                available: samplePanel.editable
                onClicked: samplePanel.run(modelData[1], true)
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: Theme.space2
            visible: !samplePanel.editable
            text: "Select a range inside one clip"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
