// SPDX-License-Identifier: GPL-3.0-or-later
//
// Automation Dip: how many dB to take off (or put on) the volume of every
// track the range reaches, and the ramps in and out (ADR-0363). Asked for by
// automation.dip with no argument (Ctrl+Alt+D, the Edit menu). Apply sends the
// command with "db=<dB>;in=<ms>;out=<ms>;lane=<volume|trim>"; a refusal keeps
// the dialog open and says why inside it. The dip is relative: the rides
// already on the lane are kept.
import QtQuick
import Sonora

Item {
    id: dialog
    property var shell: null
    property var session: null
    property string lane: "volume"
    property int tracks: 0
    property string problem: ""
    visible: false
    anchors.fill: parent
    z: 9

    readonly property real maxDb: 48
    readonly property real dbValue: parseNumber(dbBox.text)
    readonly property real inValue: parseNumber(inBox.text)
    readonly property real outValue: parseNumber(outBox.text)
    readonly property bool valid: isFinite(dbValue) && Math.abs(dbValue) <= maxDb
                                  && isFinite(inValue) && inValue >= 0
                                  && isFinite(outValue) && outValue >= 0
    // No range on an audio track: nothing to dip, so nothing to confirm.
    readonly property bool canApply: tracks > 0 && valid

    function parseNumber(text) {
        const t = text.trim()
        return t.length === 0 ? NaN : Number(t)
    }
    function show(db, inMs, outMs, lane, tracks) {
        dialog.lane = lane
        dialog.tracks = tracks
        problem = ""
        dbBox.text = db.toFixed(1)
        inBox.text = inMs.toFixed(0)
        outBox.text = outMs.toFixed(0)
        visible = true
        dbBox.input.forceActiveFocus()
        dbBox.input.selectAll()
    }
    function close() {
        visible = false
        dbBox.input.focus = false
        inBox.input.focus = false
        outBox.input.focus = false
        if (shell) shell.setTextEntry(false)
    }
    function apply() {
        if (!canApply) {
            problem = tracks > 0 ? "Enter dB between -48 and 48 and ramps of 0 ms or more"
                                 : "Select a time range on an audio track first"
            return
        }
        const args = "db=" + dbValue + ";in=" + inValue + ";out=" + outValue + ";lane=" + lane
        if (shell.invokeWith("automation.dip", -1, args)) close()
        else problem = shell.statusText
    }

    component NumberBox: Rectangle {
        id: box
        property alias text: field.text
        property alias input: field
        signal accepted()
        width: 90
        height: 26
        radius: Theme.radiusSmall
        color: Theme.window
        border.color: field.activeFocus ? Theme.accent : Theme.borderStrong
        TextInput {
            id: field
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

    MouseArea {
        anchors.fill: parent
        onClicked: dialog.close()
    }
    Rectangle {
        objectName: "dipDialog"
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
                objectName: "dipTitle"
                text: "Automation Dip"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Text {
                objectName: "dipScope"
                width: parent.width
                wrapMode: Text.Wrap
                text: dialog.tracks > 0
                      ? "On " + dialog.tracks + (dialog.tracks === 1 ? " track" : " tracks")
                        + ", across the selected range. The automation already there is kept."
                      : "Select a time range on an audio track first."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 90
                    text: "Change (dB)"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                NumberBox { id: dbBox; objectName: "dipDb" }
            }
            Row {
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 90
                    text: "Ramp in (ms)"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                NumberBox { id: inBox; objectName: "dipIn" }
            }
            Row {
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 90
                    text: "Ramp out (ms)"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                NumberBox { id: outBox; objectName: "dipOut" }
            }
            Row {
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 90
                    text: "Lane"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Row {
                    spacing: 2
                    SButton {
                        objectName: "dipLane_volume"
                        text: "Volume"
                        implicitWidth: 84
                        active: dialog.lane === "volume"
                        onClicked: dialog.lane = "volume"
                    }
                    SButton {
                        objectName: "dipLane_trim"
                        text: "Volume Trim"
                        implicitWidth: 96
                        active: dialog.lane === "trim"
                        onClicked: dialog.lane = "trim"
                    }
                }
            }
            Text {
                objectName: "dipProblem"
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
                Row {
                    anchors.right: parent.right
                    spacing: Theme.space2
                    SButton {
                        objectName: "dipCancel"
                        text: "Cancel"
                        implicitHeight: 24
                        onClicked: dialog.close()
                    }
                    SButton {
                        objectName: "dipApply"
                        text: "Apply"
                        implicitHeight: 24
                        enabled: dialog.canApply
                        onClicked: dialog.apply()
                    }
                }
            }
        }
    }
}
