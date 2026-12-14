// SPDX-License-Identifier: GPL-3.0-or-later
//
// The inserts A to E of an Edit track header, and the "Pitch" marker after
// them. The plug-ins are read here and edited in Mix; a right-click offers the
// Pitch editor where the track has it.
import QtQuick
import Sonora

Row {
    id: row
    required property var owner
    required property int track
    required property real bandWidth
    readonly property var pitch: owner.pitchPanel ?? null
    readonly property bool marked: pitch !== null && pitch.tunedTracks.indexOf(track) >= 0
    readonly property real cellWidth: (bandWidth - 8 - (marked ? marker.width + spacing : 0)) / 5

    spacing: 2
    Repeater {
        model: row.owner.inserts === null ? 0 : 5
        HeaderCell {
            id: cell
            required property int index
            width: row.cellWidth
            info: row.owner.inserts.strips[row.track] !== undefined
                  ? row.owner.inserts.strips[row.track].slots[index]
                  : ({ present: false, letter: String.fromCharCode(65 + index) })
            label: info.present ? info.name : info.letter
            offersMenu: () => row.pitch !== null && row.pitch.offeredFor(row.track)
            onClicked: row.owner.session.setWindow("mix")
            onMenuRequested: (x, y) => row.owner.showPitchMenu(row.track, cell, x, y)
        }
    }
    PitchMarker {
        id: marker
        objectName: "headerPitchMarker" + row.track
        visible: row.marked
        onClicked: row.pitch.reopen(row.track)
    }
}
