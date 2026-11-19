// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pro Tools' Groups list, at the left of the Edit window: one row per
// group. The dot switches the group on or off (suspend), a click on the
// name selects its members, the eye hides or shows them in the Edit and
// Mix windows, and the row's menu renames, recolours the members, feeds a
// new aux bus from the group (sends, or the members' outputs as a submix)
// or deletes the group. Every change is one undo step; a refusal is held.
import QtQuick
import Sonora

Rectangle {
    id: list
    property var session: null
    property var shell: null
    // TrackViewModel (Show/Hide Tracks); null where it is not wired.
    property var views: null
    property bool open: true
    // Hide in the Mix window too: the shell forwards it to the Mix window.
    signal membersHidden(var members, bool hidden)
    // The menu's Edit Group...: the shell opens the dialog.
    signal editGroupRequested(int group)
    readonly property var groups: session !== null ? session.groupList : []
    // Closed it shrinks to a rail just wide enough for its opener. The opener
    // used to float over the Edit window's corner, on the Markers row and the
    // first track header; the rail keeps it in a column of its own.
    readonly property int railWidth: 14 + 2 * Theme.space1
    width: open ? 168 : railWidth
    z: 2
    color: Theme.panel
    clip: true

    // The window.groups_list command and the opener share one state in the
    // session, so a key reaches the list at any window width.
    onOpenChanged: {
        if (session !== null && session.groupsListOpen !== open) session.groupsListOpen = open
    }
    onSessionChanged: {
        if (session !== null) session.groupsListOpen = open
    }
    Connections {
        target: list.session
        function onGroupsListOpenChanged() {
            if (list.session.groupsListOpen !== list.open) list.open = list.session.groupsListOpen
        }
    }

    function membersHiddenNow(members) {
        if (views === null || members.length === 0) return false
        const rows = views.rows
        for (const m of members) {
            const r = rows[m]
            if (r === undefined || r.hidden !== true) return false
        }
        return true
    }
    // Hides or shows `members` in the Edit and Mix windows. A track the views
    // refuse to hide (record-armed) stays shown in both.
    function setHidden(members, hidden) {
        let applied = members
        if (views !== null) {
            for (const m of members) views.setHiddenHeld(m, hidden)
            const rows = views.rows
            applied = members.filter(m => rows[m] !== undefined && rows[m].hidden === hidden)
        }
        membersHidden(applied, hidden)
    }
    // Show Only: the members shown, every other track hidden. Tracks only:
    // buses, aux and VCA strips keep their state. Armed tracks stay visible.
    function showOnly(members) {
        const others = []
        const n = session !== null ? session.trackNames.length : 0
        for (let i = 0; i < n; ++i) if (members.indexOf(i) < 0) others.push(i)
        if (views !== null) views.showOnlyHeld(members)
        const rows = views !== null ? views.rows : null
        membersHidden(members, false)
        membersHidden(rows === null ? others : others.filter(i => rows[i] !== undefined && rows[i].hidden === true), true)
    }
    // Select Members; hidden members stay hidden and the status line says how many.
    function selectMembers(group) {
        const members = groups[group].members
        session.selectGroup(group)
        let hidden = 0
        if (views !== null) {
            const rows = views.rows
            for (const m of members) if (rows[m] !== undefined && rows[m].hidden === true) ++hidden
        }
        if (hidden > 0 && shell !== null)
            shell.say(hidden + " of " + members.length + " members hidden")
    }

    Rectangle {
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
        width: 1; color: Theme.borderSubtle
    }
    SButton {
        objectName: "groupsListToggle"
        x: list.open ? parent.width - width - Theme.space1 : Theme.space1
        y: Theme.space1
        implicitWidth: 14; implicitHeight: 18
        fontPx: Theme.textCaption
        text: list.open ? "◂" : "▸"
        onClicked: list.open = !list.open
    }
    // Folded, the rail says what it holds, so the list can be found.
    Text {
        objectName: "groupsRailLabel"
        visible: !list.open
        x: list.railWidth / 2 - width / 2 + 1
        y: 30
        width: 12
        text: "G\nr\no\nu\np\ns"
        horizontalAlignment: Text.AlignHCenter
        lineHeight: 0.9
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    Text {
        visible: list.open
        x: Theme.space2; y: Theme.space1 + 2
        text: "Groups"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
    SButton {
        objectName: "groupsListNew"
        visible: list.open
        x: list.width - 2 * 14 - 2 * Theme.space1 - 4
        y: Theme.space1
        implicitWidth: 18; implicitHeight: 18
        fontPx: Theme.textCaption
        text: "+"
        onClicked: list.shell.invoke("group.new", -1)
    }
    Text {
        visible: list.open && list.groups.length === 0
        x: Theme.space2; y: 32
        width: list.width - 2 * Theme.space2
        wrapMode: Text.WordWrap
        text: "No groups. Select tracks (Shift or Ctrl-click their names), then Ctrl+G."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }

    Column {
        visible: list.open
        y: 28
        width: list.width - 1
        Repeater {
            model: list.groups
            Rectangle {
                id: row
                required property var modelData
                required property int index
                objectName: "groupRow" + index
                readonly property bool hidden: list.membersHiddenNow(modelData.members)
                width: parent.width; height: 24
                color: rowArea.containsMouse ? Theme.hover : "transparent"
                MouseArea {
                    id: rowArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (mouse) => {
                        if (mouse.button === Qt.RightButton) groupMenu.show(row.index, row)
                        else list.selectMembers(row.index)
                    }
                    onDoubleClicked: rename.begin(row.index, row.modelData.name, row)
                }
                SButton {
                    objectName: "groupActive" + row.index
                    x: Theme.space1; anchors.verticalCenter: parent.verticalCenter
                    implicitWidth: 18; implicitHeight: 18; fontPx: Theme.textCaption
                    text: row.modelData.active ? "●" : "○"
                    active: row.modelData.active
                    onClicked: list.session.setGroupActive(row.index, !row.modelData.active)
                }
                Rectangle {
                    x: 24; anchors.verticalCenter: parent.verticalCenter
                    width: 4; height: 16
                    color: Theme.paletteColour(row.modelData.colour)
                }
                Text {
                    x: 32; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 64
                    elide: Text.ElideRight
                    text: row.modelData.name
                    color: row.modelData.active ? Theme.text : Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    anchors { right: eye.left; rightMargin: 2; verticalCenter: parent.verticalCenter }
                    text: row.modelData.kind === "Edit/Mix" ? "E/M" : row.modelData.kind[0]
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
                SButton {
                    id: eye
                    objectName: "groupHide" + row.index
                    anchors { right: more.left; rightMargin: 2; verticalCenter: parent.verticalCenter }
                    implicitWidth: 18; implicitHeight: 18; fontPx: Theme.textCaption
                    text: row.hidden ? "–" : "◉"
                    active: row.hidden
                    onClicked: list.setHidden(row.modelData.members, !row.hidden)
                }
                SButton {
                    id: more
                    objectName: "groupMenu" + row.index
                    anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    implicitWidth: 16; implicitHeight: 18; fontPx: Theme.textCaption
                    text: "▾"
                    onClicked: groupMenu.show(row.index, row)
                }
            }
        }
    }

    // In-place rename, as Pro Tools' double-click on a group's name.
    Rectangle {
        id: rename
        property int group: -1
        visible: group >= 0
        z: 5
        x: 30; width: list.width - 36; height: 22
        color: Theme.window
        border.color: Theme.accent
        function begin(g, name, at) {
            group = g
            y = at.y + 28 + 1
            renameInput.text = name
            renameInput.forceActiveFocus()
            renameInput.selectAll()
        }
        function end(commit) {
            if (commit && group >= 0) list.session.renameGroup(group, renameInput.text)
            group = -1
            renameInput.focus = false
        }
        TextInput {
            id: renameInput
            objectName: "groupRenameInput"
            anchors { fill: parent; leftMargin: 4; rightMargin: 4 }
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            onActiveFocusChanged: {
                if (list.shell) list.shell.setTextEntry(activeFocus)
                if (!activeFocus && rename.group >= 0) rename.end(false)
            }
            Keys.onReturnPressed: rename.end(true)
            Keys.onEnterPressed: rename.end(true)
            Keys.onEscapePressed: rename.end(false)
        }
    }

    GroupMenu {
        id: groupMenu
        list: list
        onRenameRequested: (g, at) => rename.begin(g, list.groups[g].name, at)
        onEditRequested: (g) => list.editGroupRequested(g)
    }
}
