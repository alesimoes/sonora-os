// SPDX-License-Identifier: GPL-3.0-or-later
//
// Edit > Remove Unused Tracks (ADR-0358 §5): the tracks that would go, by
// name, before any does, each with a tick. A track with plug-ins or with its
// input monitored comes unticked. Up/Down choose, Space ticks, Return
// removes the ticked ones (undo restores them), Esc cancels.
import QtQuick
import Sonora

Rectangle {
    id: dlg
    required property var shell
    // Not read back from `visible`, which is false while a parent is hidden.
    property bool asking: false
    property var names: []
    property var ids: []
    property var ticked: []
    readonly property int tickedCount: ticked.filter(function (t) { return t }).length
    objectName: "unusedTracksPanel"
    visible: asking
    width: 380
    height: col.implicitHeight + 2 * Theme.space4
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    MouseArea { anchors.fill: parent }

    function show(list, idList, tickList) {
        names = list
        ids = idList
        ticked = tickList
        asking = true
        listView.currentIndex = 0
        forceActiveFocus()
    }
    // Rows past `ids` (the "N more" line) carry no track and no tick.
    function toggle(i) {
        if (i < 0 || i >= ids.length) return
        var t = ticked.slice()
        t[i] = !t[i]
        ticked = t
    }
    function argument() {
        var a = "confirmed:"
        for (var i = 0; i < ids.length; ++i) {
            if (ticked[i]) a += ids[i] + ","
        }
        return a
    }
    function accept() {
        if (tickedCount === 0) return
        asking = false
        shell.invokeWith("edit.remove_unused_tracks", -1, argument())
    }
    Keys.onReturnPressed: accept()
    Keys.onEnterPressed: accept()
    Keys.onEscapePressed: asking = false
    Keys.onSpacePressed: toggle(listView.currentIndex)
    Keys.onUpPressed: listView.decrementCurrentIndex()
    Keys.onDownPressed: listView.incrementCurrentIndex()

    Column {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
        spacing: Theme.space3
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: "Remove the ticked tracks? They have no clips, are not armed and have no send or automation. "
                  + "Tracks with plug-ins or a monitored input start unticked. Undo restores them; no file is touched."
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        ListView {
            id: listView
            objectName: "unusedTracksList"
            width: parent.width
            height: Math.min(contentHeight, 240)
            clip: true
            model: dlg.names
            delegate: Rectangle {
                id: row
                required property int index
                required property string modelData
                readonly property bool track: index < dlg.ids.length
                width: ListView.view.width
                height: 22
                color: ListView.isCurrentItem && track ? Theme.hover : "transparent"
                Rectangle {
                    id: box
                    visible: row.track
                    anchors { left: parent.left; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    width: 14
                    height: 14
                    radius: Theme.radiusSmall
                    color: Theme.raised
                    border.color: Theme.borderStrong
                    Rectangle { anchors { fill: parent; margins: 3 } visible: row.track && !!dlg.ticked[row.index]; color: Theme.text }
                }
                Text {
                    anchors { left: box.right; leftMargin: Theme.space2; right: parent.right; verticalCenter: parent.verticalCenter }
                    elide: Text.ElideRight
                    text: row.modelData
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: row.track
                    onClicked: { listView.currentIndex = row.index; dlg.toggle(row.index) }
                }
            }
        }
        Row {
            anchors.right: parent.right
            spacing: Theme.space2
            SButton {
                objectName: "unusedTracksCancel"
                text: "Cancel"
                implicitHeight: 24
                onClicked: dlg.asking = false
            }
            SButton {
                objectName: "unusedTracksRemove"
                text: "Remove"
                implicitHeight: 24
                active: dlg.tickedCount > 0
                onClicked: dlg.accept()
            }
        }
    }
}
