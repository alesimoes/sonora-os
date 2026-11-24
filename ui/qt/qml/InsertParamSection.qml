// SPDX-License-Identifier: GPL-3.0-or-later
//
// One named group of an insert's controls (ADR-0304): a heading that folds the
// group shut, and a grid of equal columns of InsertParamCell. The columns are
// as many as fit at the least width a cell needs; that width grows, up to a
// cap, for a group whose readouts are wide. A choice takes a whole row. Every
// cell is as tall as its content, so rows never overlap.
import QtQuick
import Sonora

Column {
    id: section
    required property var modelData
    required property var inserts
    // Where a drop-down draws its list (an item that does not clip).
    property Item popupParent: null
    property var shell: null
    property bool wheelEnabled: true
    // The widest readout seen in this group, only ever growing, so a value
    // that gets longer while a knob is dragged does not reshuffle the grid.
    property real asked: 0
    readonly property real cellMin: Math.min(Theme.insertCellMax, Math.max(Theme.insertCellMin, asked))
    readonly property int columns: Math.max(1, Math.floor(width / cellMin))
    readonly property real cell: Math.floor(width / columns)
    readonly property bool named: modelData.name.length > 0
    // layoutRevision is read only so that the binding runs again when a
    // section is folded or opened.
    readonly property bool collapsed: named && inserts !== null && inserts.layoutRevision >= 0
                                      && inserts.sectionCollapsed(modelData.name)
    objectName: "section_" + modelData.name
    spacing: 0

    Item {
        id: header
        objectName: "sectionHeader_" + section.modelData.name
        visible: section.named
        width: parent.width
        height: visible ? title.implicitHeight + Theme.space2 : 0
        Text {
            id: title
            anchors { left: parent.left; right: chevron.left; verticalCenter: parent.verticalCenter }
            elide: Text.ElideRight
            text: section.modelData.name.toUpperCase()
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            id: chevron
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: section.collapsed ? "+" : "-"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
        }
        MouseArea {
            anchors.fill: parent
            onClicked: section.inserts.setSectionCollapsed(section.modelData.name, !section.collapsed)
        }
    }
    Rectangle {
        visible: section.named
        width: parent.width
        height: visible ? 1 : 0
        color: Theme.borderSubtle
    }
    Flow {
        id: grid
        objectName: "sectionBody_" + section.modelData.name
        visible: !section.collapsed
        width: section.width
        spacing: 0
        Repeater {
            model: section.modelData.params
            InsertParamCell {
                inserts: section.inserts
                popupParent: section.popupParent
                shell: section.shell
                wheelEnabled: section.wheelEnabled
                cellWidth: control === "choices" ? grid.width : section.cell
                onReadoutNeedChanged: if (readoutNeed > section.asked) section.asked = readoutNeed
                Component.onCompleted: if (readoutNeed > section.asked) section.asked = readoutNeed
            }
        }
    }
}
