// SPDX-License-Identifier: GPL-3.0-or-later
//
// A group's menu, in the Edit and the Mix window: Edit Group (first), Select Members, Show/Hide,
// Show Only, Rename, the members' colour, Create Send (a send from every member to a new aux bus), Route to
// New Aux (every member's output to a new aux bus: a submix) and Dissolve.
// Drawn over the whole window so it is never cut off by the narrow list.
import QtQuick
import Sonora

Item {
    id: menu
    required property Item list
    property int group: -1
    signal renameRequested(int group, Item at)
    signal editRequested(int group)
    parent: list.Window.window !== null ? list.Window.window.contentItem : list
    anchors.fill: parent
    visible: false
    z: 50
    property Item anchorRow: null

    readonly property var row: group >= 0 && group < list.groups.length ? list.groups[group] : null

    function show(g, at) {
        group = g
        anchorRow = at
        const p = at.mapToItem(menu.parent, at.width, 0)
        panel.x = Math.min(p.x, menu.width - panel.width - 4)
        panel.y = Math.min(p.y, menu.height - panel.height - 4)
        visible = true
    }
    function close() { visible = false }
    function run(f) { close(); f() }

    MouseArea { anchors.fill: parent; onClicked: menu.close() }
    Rectangle {
        id: panel
        objectName: "groupMenuPanel"
        width: 230
        height: items.implicitHeight + 2 * Theme.space1
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }
        Column {
            id: items
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space1 }
            spacing: 2
            Repeater {
                model: menu.row === null ? [] : [
                    { name: "groupEdit", label: "Edit Group…" },
                    { name: "groupSelect", label: "Select Members" },
                    { name: "groupShowHide", label: menu.list.membersHiddenNow(menu.row) ? "Show Members" : "Hide Members" },
                    { name: "groupShowOnly", label: "Show Only" },
                    { name: "groupRename", label: "Rename…" },
                    { name: "groupSend", label: "Create Send to New Aux" },
                    { name: "groupSubmix", label: "Route Outputs to New Aux" },
                    { name: "groupDelete", label: "Dissolve Group" }
                ]
                SButton {
                    required property var modelData
                    objectName: modelData.name
                    width: items.width
                    implicitHeight: 24
                    alignLeft: true
                    bold: false
                    text: modelData.label
                    onClicked: {
                        const g = menu.group
                        const s = menu.list.session
                        const at = menu.anchorRow
                        menu.close()
                        switch (modelData.name) {
                        case "groupSelect": menu.list.selectMembers(g); break
                        case "groupShowOnly": menu.list.showRowOnly(menu.list.groups[g]); break
                        case "groupEdit": menu.editRequested(g); break
                        case "groupShowHide":
                            menu.list.setRowHidden(menu.list.groups[g],
                                                !menu.list.membersHiddenNow(menu.list.groups[g]))
                            break
                        case "groupRename": menu.renameRequested(g, at); break
                        case "groupSend": s.routeGroup(g, false); break
                        case "groupSubmix": s.routeGroup(g, true); break
                        case "groupDelete": s.deleteGroup(g); break
                        }
                    }
                }
            }
            Text {
                visible: busRows.count > 0
                text: "Buses in the group"
                leftPadding: Theme.space2
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
            Repeater {
                id: busRows
                model: menu.row === null || menu.list.session === null
                       ? [] : menu.list.session.busChoices(menu.group)
                SButton {
                    required property var modelData
                    objectName: "groupBus" + modelData.bus
                    width: items.width
                    implicitHeight: 22
                    alignLeft: true
                    bold: false
                    text: (modelData.member ? "☑  " : "☐  ") + modelData.name
                    onClicked: menu.list.session.setBusInGroup(menu.group, modelData.bus,
                                                               !modelData.member)
                }
            }
            Text {
                text: "Colour the members"
                leftPadding: Theme.space2
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
            Grid {
                columns: 8
                spacing: 2
                leftPadding: Theme.space2
                Repeater {
                    model: 16
                    Rectangle {
                        required property int index
                        objectName: "groupColour" + index
                        width: 24; height: 16
                        radius: Theme.radiusSmall
                        color: Theme.paletteColour(index)
                        border.color: Theme.text
                        border.width: menu.row !== null && menu.row.colour === index ? 2 : 0
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                const g = menu.group
                                menu.close()
                                menu.list.session.colourGroup(g, parent.index)
                            }
                        }
                    }
                }
            }
        }
    }
}
