// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fades: shape, length and, for a crossfade, alignment of what the selection
// spans, with a preview of the curves. Asked for by edit.fades with no
// argument (Ctrl+F, the Edit menu, the toolbar). Apply sends the command with
// "<shape> <ms> <align>"; a refusal (short handles, a fade that would run into
// another) keeps the dialog open and says why inside it. Remove takes away
// the fade or crossfade that is there.
import QtQuick
import Sonora

Item {
    id: dialog
    property var shell: null
    property var session: null
    property string kind: "crossfade"
    property string shape: "equal_power"
    property string align: "centre"
    property bool existing: false
    property string problem: ""
    visible: false
    anchors.fill: parent
    z: 9

    readonly property var shapes: [["linear", "Linear"], ["equal_power", "Equal power"],
                                   ["s_curve", "S-curve"]]
    readonly property var aligns: [["pre", "Pre"], ["centre", "Centre"], ["post", "Post"]]
    readonly property string title: kind === "crossfade" ? "Crossfade at the cut"
                                  : kind === "fade_both" ? "Fade in and out"
                                  : kind === "fade_in" ? "Fade in" : "Fade out"

    function show(kind, shape, ms, align, existing) {
        dialog.kind = kind
        dialog.shape = shape
        dialog.align = align
        dialog.existing = existing
        problem = ""
        lengthInput.text = ms.toFixed(1)
        visible = true
        lengthInput.forceActiveFocus()
        lengthInput.selectAll()
    }
    function close() {
        visible = false
        lengthInput.focus = false
        if (shell) shell.setTextEntry(false)
    }
    function apply() {
        if (shell.invokeWith("edit.fades", -1, shape + " " + lengthInput.text.trim() + " " + align)) close()
        else problem = shell.statusText
    }
    function remove() {
        if (shell.invokeWith("edit.fades_remove", -1, "")) close()
        else problem = shell.statusText
    }

    MouseArea {
        anchors.fill: parent
        onClicked: dialog.close()
    }
    Rectangle {
        objectName: "fadesDialog"
        z: 10
        anchors.centerIn: parent
        width: 380
        height: column.implicitHeight + 2 * Theme.space4
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Column {
            id: column
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space2

            Text {
                objectName: "fadesTitle"
                text: "Fades: " + dialog.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            FadeCurvePreview {
                objectName: "fadesPreview"
                width: parent.width
                session: dialog.session
                kind: dialog.kind
                shape: dialog.shape
                align: dialog.align
            }
            Row {
                spacing: 2
                Repeater {
                    model: dialog.shapes
                    SButton {
                        required property var modelData
                        objectName: "fadesShape_" + modelData[0]
                        text: modelData[1]
                        implicitWidth: 84
                        active: dialog.shape === modelData[0]
                        onClicked: dialog.shape = modelData[0]
                    }
                }
            }
            Row {
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Length (ms)"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Rectangle {
                    width: 90
                    height: 26
                    radius: Theme.radiusSmall
                    color: Theme.window
                    border.color: lengthInput.activeFocus ? Theme.accent : Theme.borderStrong
                    TextInput {
                        id: lengthInput
                        objectName: "fadesLength"
                        anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        color: Theme.text
                        selectionColor: Theme.selectionFill
                        selectedTextColor: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } }
                        onActiveFocusChanged: if (dialog.shell) dialog.shell.setTextEntry(activeFocus)
                        onTextEdited: dialog.problem = ""
                        Keys.onEscapePressed: dialog.close()
                        Keys.onReturnPressed: dialog.apply()
                        Keys.onEnterPressed: dialog.apply()
                    }
                }
            }
            Row {
                visible: dialog.kind === "crossfade"
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Alignment"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Row {
                    spacing: 2
                    Repeater {
                        model: dialog.aligns
                        SButton {
                            required property var modelData
                            objectName: "fadesAlign_" + modelData[0]
                            text: modelData[1]
                            implicitWidth: 60
                            active: dialog.align === modelData[0]
                            onClicked: dialog.align = modelData[0]
                        }
                    }
                }
            }
            Text {
                objectName: "fadesProblem"
                visible: dialog.problem.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                text: dialog.problem
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Item {
                width: parent.width
                height: 24
                SButton {
                    objectName: "fadesRemove"
                    visible: dialog.existing
                    anchors.left: parent.left
                    text: "Remove"
                    implicitHeight: 24
                    onClicked: dialog.remove()
                }
                Row {
                    anchors.right: parent.right
                    spacing: Theme.space2
                    SButton {
                        objectName: "fadesCancel"
                        text: "Cancel"
                        implicitHeight: 24
                        onClicked: dialog.close()
                    }
                    SButton {
                        objectName: "fadesApply"
                        text: dialog.existing ? "Change" : "Apply"
                        implicitHeight: 24
                        onClicked: dialog.apply()
                    }
                }
            }
        }
    }
}
