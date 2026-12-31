// SPDX-License-Identifier: GPL-3.0-or-later
//
// One named group of an insert's controls (ADR-0304): a heading that folds the
// group shut (a chevron, the whole row the target), and a grid of equal columns of InsertParamCell. The columns are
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
    // The band of the response graph this group sets, when it is dynamic, and
    // how far it stands from its set gain now: the number the graph shows.
    readonly property var dynBand: named && inserts !== null
                                   ? (inserts.panelNodes?.find(n => n.name === modelData.name && n.dynMeter !== ""
                                                                   && !n.bypassed) ?? null) : null
    readonly property var dynNow: dynBand !== null ? inserts.panelMeterValues[dynBand.dynMeter] : undefined
    // The band whether dynamic or not, when it has a threshold and says its level.
    readonly property var levelBand: named && inserts !== null
                                     ? (inserts.panelNodes?.find(n => n.name === modelData.name && !n.bypassed
                                                                     && n.hasThreshold === true
                                                                     && n.levelMeter !== "") ?? null) : null
    objectName: "section_" + modelData.name
    spacing: 0

    // The heading is the fold control: the whole row is the target, it lights
    // under the pointer, and a folded group says how much it hides.
    Rectangle {
        id: header
        objectName: "sectionHeader_" + section.modelData.name
        visible: section.named
        width: parent.width
        height: visible ? 24 : 0
        radius: Theme.radiusSmall
        color: headerArea.containsMouse ? Theme.raised : "transparent"
        Icon {
            id: chevron
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            width: 14; height: 14
            name: "chevron-down"
            rotation: section.collapsed ? -90 : 0
            color: headerArea.containsMouse ? Theme.text : Theme.textSecondary
        }
        Text {
            id: title
            anchors { left: chevron.right; leftMargin: 2; right: moved.left; rightMargin: Theme.space1
                      verticalCenter: parent.verticalCenter }
            elide: Text.ElideRight
            text: section.modelData.name.toUpperCase()
            color: headerArea.containsMouse || !section.collapsed ? Theme.text : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            id: moved
            objectName: "sectionDynamic_" + section.modelData.name
            anchors { right: folded.left; rightMargin: visible ? Theme.space1 : 0; verticalCenter: parent.verticalCenter }
            width: visible ? implicitWidth : 0
            visible: section.dynNow !== undefined && section.dynNow.valid === true
            text: visible ? "NOW " + section.dynNow.text : ""
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold; features: { "tnum": 1 } }
        }
        Text {
            id: folded
            objectName: "sectionFolded_" + section.modelData.name
            anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
            width: visible ? implicitWidth : 0
            visible: section.collapsed
            text: section.modelData.params.length === 1 ? "1 control hidden"
                                                        : section.modelData.params.length + " controls hidden"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        MouseArea {
            id: headerArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: section.inserts.setSectionCollapsed(section.modelData.name, !section.collapsed)
        }
        Accessible.role: Accessible.Button
        Accessible.name: section.modelData.name + (section.collapsed ? ", folded" : ", open")
    }
    Rectangle {
        visible: section.named
        width: parent.width
        height: visible ? 1 : 0
        color: Theme.borderSubtle
    }
    // Air between the rule and the first row of controls.
    Item { visible: section.named && !section.collapsed; width: 1; height: visible ? Theme.space1 : 0 }
    BandDynamicsView {
        objectName: "sectionLevel_" + section.modelData.name
        visible: !section.collapsed && shown
        width: section.width
        height: visible ? implicitHeight + Theme.space1 : 0
        band: section.levelBand
        values: visible ? section.inserts.panelMeterValues : ({})
        ink: Theme.textSecondary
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
