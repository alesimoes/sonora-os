// SPDX-License-Identifier: GPL-3.0-or-later
//
// Edit Group: the name and the members of one group, as a checklist of every
// track in session order. A track that is also in other groups is not
// locked (ADR-0287); the groups it is in show as a grey "also in" hint.
// OK is one undo step. With fewer than two ticked the OK button becomes
// Dissolve Group, because a group of one links nothing. A refusal stays in
// the dialog.
import QtQuick
import Sonora

Item {
    id: dialog
    property var shell: null
    property var session: null
    property int group: -1
    property var ticked: ({})
    // The bus indices ticked, and the buses offered (those with a strip).
    property var tickedBuses: ({})
    property var buses: []
    property string problem: ""
    visible: false
    anchors.fill: parent
    z: 9

    readonly property var row: group >= 0 && session !== null && group < session.groupList.length
                               ? session.groupList[group] : null
    readonly property int tickedCount: Object.keys(ticked).length
    readonly property int busCount: Object.keys(tickedBuses).length
    readonly property bool dissolves: tickedCount + busCount < 2

    function show(g) {
        const members = session.groupList[g].members
        const t = {}
        for (const m of members) t[m] = true
        ticked = t
        buses = session.busChoices(g)
        const b = {}
        for (const row of buses) if (row.member) b[row.bus] = true
        tickedBuses = b
        group = g
        problem = ""
        nameInput.text = session.groupList[g].name
        visible = true
        nameInput.forceActiveFocus()
        nameInput.selectAll()
    }
    function close() {
        visible = false
        group = -1
        nameInput.focus = false
        if (shell) shell.setTextEntry(false)
    }
    function toggle(i) {
        const t = Object.assign({}, ticked)
        if (t[i] === true) delete t[i]; else t[i] = true
        ticked = t
    }
    function toggleBus(i) {
        const t = Object.assign({}, tickedBuses)
        if (t[i] === true) delete t[i]; else t[i] = true
        tickedBuses = t
    }
    // Other groups of track `i`, by name; this group is not "other".
    function alsoIn(i) {
        const tags = session.trackGroupTags[i] || []
        return tags.filter(g => g.group !== dialog.group).map(g => g.name).join(", ")
    }
    function apply() {
        if (dissolves) {
            if (session.deleteGroup(group)) close()
            return
        }
        const members = Object.keys(ticked).map(k => parseInt(k))
        const busList = Object.keys(tickedBuses).map(k => parseInt(k))
        if (session.editGroupStrips(group, nameInput.text, members, busList)) close()
    }
    Connections {
        target: dialog.session
        function onRefused(why) { if (dialog.visible) dialog.problem = why }
    }

    MouseArea { anchors.fill: parent; onClicked: dialog.close() }
    Rectangle {
        objectName: "editGroupDialog"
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
                text: "Edit Group  ·  " + dialog.tickedCount + " tracks"
                      + (dialog.busCount > 0 ? "  ·  " + dialog.busCount + " buses" : "")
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
                        objectName: "editGroupName"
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
            Rectangle {
                width: parent.width; height: 220
                radius: Theme.radiusSmall
                color: Theme.window
                border.color: Theme.borderSubtle
                clip: true
                ListView {
                    id: list
                    objectName: "editGroupTracks"
                    anchors.fill: parent
                    boundsBehavior: Flickable.StopAtBounds
                    model: dialog.session !== null ? dialog.session.trackNames : []
                    delegate: Rectangle {
                        required property int index
                        required property string modelData
                        objectName: "editGroupRow" + index
                        readonly property bool on: dialog.ticked[index] === true
                        width: list.width; height: 22
                        color: rowArea.containsMouse ? Theme.hover : "transparent"
                        Text {
                            x: Theme.space2; anchors.verticalCenter: parent.verticalCenter
                            text: parent.on ? "☑" : "☐"
                            color: parent.on ? Theme.accent : Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                        }
                        Text {
                            x: 28; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * 0.5
                            elide: Text.ElideRight
                            text: modelData
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                        Text {
                            objectName: "editGroupAlso" + index
                            anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                            width: parent.width * 0.4
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideRight
                            readonly property string names: dialog.alsoIn(index)
                            text: names.length > 0 ? "also in: " + names : ""
                            color: Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                        }
                        MouseArea {
                            id: rowArea
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: dialog.toggle(index)
                        }
                    }
                }
            }
            Flow {
                visible: dialog.buses.length > 0
                width: parent.width
                spacing: Theme.space1
                Repeater {
                    model: dialog.buses
                    SButton {
                        required property var modelData
                        objectName: "editGroupBus" + modelData.bus
                        implicitWidth: 124; implicitHeight: 22; bold: false
                        text: (dialog.tickedBuses[modelData.bus] === true ? "☑ " : "☐ ") + modelData.name
                        onClicked: dialog.toggleBus(modelData.bus)
                    }
                }
            }
            Text {
                visible: dialog.dissolves
                width: parent.width
                wrapMode: Text.WordWrap
                text: "A group needs two or more tracks or buses. Dissolve Group removes the group and keeps them."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                objectName: "editGroupProblem"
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
                SButton {
                    objectName: "editGroupOk"
                    text: dialog.dissolves ? "Dissolve Group" : "OK"
                    implicitWidth: dialog.dissolves ? 120 : 80
                    active: true
                    onClicked: dialog.apply()
                }
            }
        }
    }
}
