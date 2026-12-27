// SPDX-License-Identifier: GPL-3.0-or-later
//
// A bus strip's menu (right-click on its name): its colour, and the mix
// groups it belongs to. Drawn over the whole window so the narrow strip
// does not cut it off.
import QtQuick
import Sonora

Item {
    id: menu
    required property Item owner
    required property SessionModel session
    property int bus: 0
    parent: owner.Window.window !== null ? owner.Window.window.contentItem : owner
    anchors.fill: parent
    visible: false
    z: 50

    readonly property var groups: session.groupList
    readonly property var member: {
        session.groupList
        return session.groupsOfBus(bus).map(t => t.group)
    }

    function show(at) {
        const p = at.mapToItem(menu.parent, at.width, 0)
        visible = true
        panel.x = Math.max(4, Math.min(p.x, menu.width - panel.width - 4))
        panel.y = Math.max(4, Math.min(p.y, menu.height - panel.height - 4))
    }
    function close() { visible = false }

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.LeftButton | Qt.RightButton; onClicked: menu.close() }
    Rectangle {
        id: panel
        objectName: "busMenuPanel"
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
            Text {
                text: "Bus colour"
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
                        objectName: "busColour" + index
                        width: 24; height: 16
                        radius: Theme.radiusSmall
                        color: Theme.paletteColour(index)
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                menu.close()
                                menu.session.setBusColour(menu.bus, parent.index)
                            }
                        }
                    }
                }
            }
            SButton {
                objectName: "busColourNone"
                width: items.width
                implicitHeight: 24
                alignLeft: true
                bold: false
                text: "No Colour"
                onClicked: {
                    menu.close()
                    menu.session.setBusColour(menu.bus, -1)
                }
            }
            Text {
                text: menu.groups.length > 0 ? "Groups"
                                             : "No groups yet: select tracks, then Ctrl+G."
                width: items.width
                wrapMode: Text.WordWrap
                leftPadding: Theme.space2
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
            Repeater {
                model: menu.groups
                SButton {
                    required property var modelData
                    required property int index
                    readonly property bool on: menu.member.indexOf(index) >= 0
                    objectName: "busGroup" + index
                    width: items.width
                    implicitHeight: 22
                    alignLeft: true
                    bold: false
                    text: (on ? "☑  " : "☐  ") + modelData.name
                    onClicked: menu.session.setBusInGroup(index, menu.bus, !on)
                }
            }
        }
    }
}
