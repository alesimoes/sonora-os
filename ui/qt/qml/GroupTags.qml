// SPDX-License-Identifier: GPL-3.0-or-later
//
// The groups a track is in, one coloured chip per group (ADR-0287: a track
// may be in several). At most `maxChips` fit; the rest fold into a "+N" chip
// whose click lists them. A click on a chip selects that group's members, a
// right-click opens that group's menu; both are signals, so a strip in the
// Mix window and a header in the Edit window act the same way.
import QtQuick
import Sonora

Item {
    id: tags
    // [{group, name, colour, active}], as SessionModel.groupsOfTrack gives it.
    property var groups: []
    property int maxChips: 2
    property int chipWidth: 28
    property int chipHeight: 12
    signal groupClicked(int group)
    signal menuRequested(int group, Item at)

    readonly property int shownCount: Math.min(groups.length, groups.length > maxChips ? maxChips : groups.length)
    readonly property var folded: groups.slice(maxChips)
    implicitWidth: Math.max(1, (shownCount + (folded.length > 0 ? 1 : 0))) * chipWidth
                   + Math.max(0, shownCount + (folded.length > 0 ? 1 : 0) - 1) * 2
    implicitHeight: chipHeight
    width: implicitWidth
    height: chipHeight

    // The one palette colour a track wears on its name plate (ADR-0297): the
    // first group in list order that is switched on, else the first group at
    // all; -1 when the track is in none. Both windows draw it from here.
    readonly property int barColour: {
        for (const g of groups) if (g.active === true) return g.colour
        return groups.length > 0 ? groups[0].colour : -1
    }

    function initials(name) { return name.length > 3 ? name.substring(0, 3) : name }

    Row {
        spacing: 2
        Repeater {
            model: tags.groups.slice(0, tags.maxChips)
            Rectangle {
                required property var modelData
                required property int index
                objectName: "groupChip" + modelData.group
                width: tags.chipWidth; height: tags.chipHeight
                radius: Theme.radiusSmall
                color: Theme.paletteColour(modelData.colour)
                opacity: modelData.active ? 1.0 : 0.4
                Text {
                    anchors { fill: parent; leftMargin: 1; rightMargin: 1 }
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: tags.initials(modelData.name)
                    color: Theme.textOnAccent
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (mouse) => {
                        if (mouse.button === Qt.RightButton) tags.menuRequested(modelData.group, parent)
                        else tags.groupClicked(modelData.group)
                    }
                }
                Hint { text: modelData.name }
            }
        }
        Rectangle {
            id: more
            objectName: "groupChipMore"
            visible: tags.folded.length > 0
            width: tags.chipWidth; height: tags.chipHeight
            radius: Theme.radiusSmall
            color: Theme.raised
            border.color: Theme.borderStrong
            Text {
                anchors.fill: parent
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: "+" + tags.folded.length
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
            }
            MouseArea { anchors.fill: parent; onClicked: foldedList.show(more) }
            Hint { text: tags.folded.map(g => g.name).join(", ") }
        }
    }

    // The groups that did not fit, over the whole window so the narrow strip
    // does not cut them off.
    Item {
        id: foldedList
        objectName: "groupChipFolded"
        parent: tags.Window.window !== null ? tags.Window.window.contentItem : tags
        anchors.fill: parent
        visible: false
        z: 60
        function show(at) {
            const p = at.mapToItem(foldedList.parent, 0, at.height + 2)
            panel.x = Math.min(p.x, foldedList.width - panel.width - 4)
            panel.y = Math.min(p.y, foldedList.height - panel.height - 4)
            visible = true
        }
        MouseArea { anchors.fill: parent; onClicked: foldedList.visible = false }
        Rectangle {
            id: panel
            width: 150
            height: col.implicitHeight + 2 * Theme.space1
            radius: Theme.radius
            color: Theme.panel
            border.color: Theme.borderStrong
            Column {
                id: col
                x: Theme.space1; y: Theme.space1
                width: parent.width - 2 * Theme.space1
                Repeater {
                    model: tags.folded
                    Rectangle {
                        required property var modelData
                        objectName: "groupFolded" + modelData.group
                        width: col.width; height: 20
                        color: foldedArea.containsMouse ? Theme.hover : "transparent"
                        Rectangle {
                            x: Theme.space1; anchors.verticalCenter: parent.verticalCenter
                            width: 4; height: 12
                            color: Theme.paletteColour(modelData.colour)
                        }
                        Text {
                            x: 16; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - Theme.space1
                            elide: Text.ElideRight
                            text: modelData.name
                            color: modelData.active ? Theme.text : Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                        MouseArea {
                            id: foldedArea
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: (mouse) => {
                                foldedList.visible = false
                                if (mouse.button === Qt.RightButton) tags.menuRequested(modelData.group, parent)
                                else tags.groupClicked(modelData.group)
                            }
                        }
                    }
                }
            }
        }
    }
}
