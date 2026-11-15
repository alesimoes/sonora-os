// SPDX-License-Identifier: GPL-3.0-or-later
//
// The chord track lane: a ruler-height strip of chord labels at their ticks.
// Double-click on empty space adds, drag moves, double-click on a label
// renames, Delete removes. It only reports intent; the ChordTrackModel
// decides (bad text is refused there) and `chords` is rebound from its rows.
import QtQuick
import Sonora

Rectangle {
    id: lane
    // [{tick, text}] from ChordTrackModel::rows(); shown sorted by tick.
    property var chords: []
    property real pixelsPerTick: 0.05
    property real scrollTicks: 0
    readonly property var sortedChords: chords.slice().sort((a, b) => a.tick - b.tick)
    property int selectedTick: -1
    property int editingTick: -1

    signal addRequested(int tick, string text)
    signal moveRequested(int fromTick, int toTick)
    signal renameRequested(int tick, string text)
    signal removeRequested(int tick)

    height: 22
    color: Theme.panel
    border.color: Theme.borderStrong
    clip: true
    focus: true

    function xOf(tick) { return (tick - scrollTicks) * pixelsPerTick }
    function tickAt(x) { return Math.max(0, Math.round(x / pixelsPerTick + scrollTicks)) }

    Keys.onDeletePressed: if (selectedTick >= 0) removeRequested(selectedTick)

    MouseArea {
        anchors.fill: parent
        onDoubleClicked: (m) => lane.addRequested(lane.tickAt(m.x), "C")
    }

    Repeater {
        model: lane.sortedChords
        delegate: Rectangle {
            id: label
            required property var modelData
            property int dragTick: modelData.tick
            x: lane.xOf(dragTick)
            width: Math.max(24, text.implicitWidth + 8)
            height: lane.height - 4
            y: 2
            radius: 3
            color: lane.selectedTick === modelData.tick ? Theme.borderStrong : Theme.panel
            border.color: Theme.borderStrong

            Text {
                id: text
                anchors.centerIn: parent
                text: label.modelData.text
                color: Theme.text
                visible: lane.editingTick !== label.modelData.tick
            }
            TextInput {
                anchors.centerIn: parent
                visible: lane.editingTick === label.modelData.tick
                text: label.modelData.text
                color: Theme.text
                onVisibleChanged: if (visible) { forceActiveFocus(); selectAll() }
                onAccepted: {
                    lane.renameRequested(label.modelData.tick, text)
                    lane.editingTick = -1
                    lane.forceActiveFocus()
                }
                Keys.onEscapePressed: { lane.editingTick = -1; lane.forceActiveFocus() }
            }
            MouseArea {
                anchors.fill: parent
                drag.target: dragProxy
                onPressed: { lane.selectedTick = label.modelData.tick; lane.forceActiveFocus() }
                onDoubleClicked: lane.editingTick = label.modelData.tick
                onReleased: {
                    const to = lane.tickAt(label.x + dragProxy.x)
                    dragProxy.x = 0
                    if (to !== label.modelData.tick)
                        lane.moveRequested(label.modelData.tick, to)
                }
                Item { id: dragProxy }
            }
        }
    }
}
