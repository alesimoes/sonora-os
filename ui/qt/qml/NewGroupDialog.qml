// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pro Tools' Create Group dialog (Ctrl+G, Track > Group…): a name, Edit, Mix
// or Edit/Mix, the attributes the group links, and a colour the members
// take. Asked for by group.new without an argument on two or more selected
// tracks; OK makes the group of the selected tracks as one undo step. A
// refusal (a taken name, a single track) keeps the dialog open
// and says why inside it.
import QtQuick
import Sonora

Item {
    id: dialog
    property var shell: null
    property var session: null
    property string kind: "both"
    property int tracks: 0
    property int colour: -1
    property var attrs: ["volume", "mute", "solo", "record", "selection"]
    property string problem: ""
    visible: false
    anchors.fill: parent
    z: 9

    readonly property var kinds: [["edit", "Edit"], ["mix", "Mix"], ["both", "Edit/Mix"]]
    readonly property var attributes: [["volume", "Volume"], ["mute", "Mute"], ["solo", "Solo"],
                                       ["record", "Record"], ["selection", "Selection"]]

    function show(name, tracks) {
        dialog.tracks = tracks
        problem = ""
        colour = -1
        nameInput.text = name
        visible = true
        nameInput.forceActiveFocus()
        nameInput.selectAll()
    }
    function close() {
        visible = false
        nameInput.focus = false
        if (shell) shell.setTextEntry(false)
    }
    function toggle(a) {
        const i = attrs.indexOf(a)
        const next = attrs.slice()
        if (i >= 0) next.splice(i, 1); else next.push(a)
        attrs = next
    }
    // Mix attributes mean nothing on an Edit group.
    function linkable(a) { return kind !== "edit" || a === "selection" }
    function apply() {
        if (session.createGroup(nameInput.text, kind, attrs, colour)) close()
    }
    Connections {
        target: dialog.session
        function onRefused(why) { if (dialog.visible) dialog.problem = why }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: dialog.close()
    }
    Rectangle {
        objectName: "newGroupDialog"
        z: 10
        anchors.centerIn: parent
        width: 420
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
                text: "Create Group  ·  " + dialog.tracks + " selected tracks"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                spacing: Theme.space2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 70
                    text: "Name"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Rectangle {
                    width: 260; height: 26
                    radius: Theme.radiusSmall
                    color: Theme.window
                    border.color: nameInput.activeFocus ? Theme.accent : Theme.borderStrong
                    TextInput {
                        id: nameInput
                        objectName: "newGroupName"
                        anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        color: Theme.text
                        selectionColor: Theme.selectionFill
                        selectedTextColor: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                        onActiveFocusChanged: if (dialog.shell) dialog.shell.setTextEntry(activeFocus)
                        Keys.onReturnPressed: dialog.apply()
                        Keys.onEnterPressed: dialog.apply()
                        Keys.onEscapePressed: dialog.close()
                    }
                }
            }
            Row {
                spacing: 2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 70 + Theme.space2 - 2
                    text: "Type"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Repeater {
                    model: dialog.kinds
                    SButton {
                        required property var modelData
                        objectName: "newGroupKind_" + modelData[0]
                        text: modelData[1]
                        implicitWidth: 84
                        active: dialog.kind === modelData[0]
                        onClicked: dialog.kind = modelData[0]
                    }
                }
            }
            // Until edits follow the group (planning/plans/ui.groups.edit_link.md).
            Text {
                objectName: "newGroupEditNote"
                width: parent.width
                visible: dialog.kind !== "mix"
                wrapMode: Text.WordWrap
                text: "Edits on the timeline do not follow a group yet. With Selection linked, "
                      + "a click on a member's name selects every member; then drag the range."
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                spacing: 2
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 70 + Theme.space2 - 2
                    text: "Links"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Repeater {
                    model: dialog.attributes
                    SButton {
                        required property var modelData
                        objectName: "newGroupAttr_" + modelData[0]
                        text: modelData[1]
                        implicitWidth: 58
                        fontPx: Theme.textCaption
                        available: dialog.linkable(modelData[0])
                        enabled: available
                        active: available && dialog.attrs.indexOf(modelData[0]) >= 0
                        onClicked: dialog.toggle(modelData[0])
                    }
                }
            }
            Item {
                id: colourRow
                objectName: "newGroupColourRow"
                width: parent.width
                height: colourFlow.height
                Text {
                    y: 4
                    width: 70 + Theme.space2 - 2
                    text: "Colour"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                // Wraps inside the dialog: 16 swatches and Keep are wider than its column.
                Flow {
                    id: colourFlow
                    x: 70 + Theme.space2 - 2
                    width: parent.width - x
                    spacing: 2
                    SButton {
                        objectName: "newGroupColourKeep"
                        text: "Keep"
                        implicitWidth: 44; fontPx: Theme.textCaption
                        active: dialog.colour < 0
                        onClicked: dialog.colour = -1
                    }
                    Repeater {
                        model: 16
                        Rectangle {
                            required property int index
                            objectName: "newGroupColour" + index
                            width: 16; height: 22
                            radius: Theme.radiusSmall
                            color: Theme.paletteColour(index)
                            border.color: Theme.text
                            border.width: dialog.colour === index ? 2 : 0
                            MouseArea { anchors.fill: parent; onClicked: dialog.colour = parent.index }
                        }
                    }
                }
            }
            Text {
                objectName: "newGroupProblem"
                width: parent.width
                visible: dialog.problem.length > 0
                wrapMode: Text.WordWrap
                text: dialog.problem
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                anchors.right: parent.right
                spacing: Theme.space2
                SButton { text: "Cancel"; implicitWidth: 80; onClicked: dialog.close() }
                SButton { objectName: "newGroupOk"; text: "OK"; implicitWidth: 80; active: true; onClicked: dialog.apply() }
            }
        }
    }
}
