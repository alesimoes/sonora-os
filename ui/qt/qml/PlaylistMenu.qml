// SPDX-License-Identifier: GPL-3.0-or-later
//
// The playlist selector (ADR-0026), from a track header, in the Edit menu's
// layout: New, Duplicate, Rename and Delete Unused, then the track's
// playlists, the active one ticked. Each item sends the command its key sends.
import QtQuick
import Sonora

MenuPopup {
    id: menu
    objectName: "playlistMenu"
    panelName: "playlistMenuPanel"
    required property SessionModel session
    // Optional features: null where the build has none.
    property var stemSplit: null
    property var pitchPanel: null
    property var stemSplitLoader: null
    property int track: -1
    property var names: []
    // Re-read each time the menu opens: offered only with a region selected.
    property bool canSplit: false
    property bool offerPitch: false
    property bool canPitch: false
    property string pitchWhy: ""

    function showFor(t, px, py) {
        track = t
        canSplit = stemSplit !== null && stemSplit.hasRegion()
        offerPitch = pitchPanel !== null && pitchPanel.available()
        canPitch = offerPitch && pitchPanel.canOpen()
        pitchWhy = offerPitch ? pitchPanel.disabledReason() : ""
        names = session.trackPlaylists(t)
        show(px, py)
    }

    entries: {
        const active = session.playlistNames[track] || ""
        const items = [
            { header: "Playlist" },
            { name: "playlistNew", label: "New", command: "track.playlist_new", argument: "", on: true },
            { name: "playlistDuplicate", label: "Duplicate", command: "track.playlist_duplicate", argument: "", on: true },
            { name: "playlistRename", label: "Rename…", command: "track.playlist_rename", argument: "", on: true },
            { name: "playlistDeleteUnused", label: "Delete Unused", command: "track.playlist_delete_unused", argument: "", on: names.length > 1 }
        ]
        if (canSplit) {
            items.push({ header: "Stems" })
            items.push({ name: "playlistSplitStems", label: "Split into stems…", command: "stems", argument: "", on: true })
        }
        if (offerPitch) {
            items.push({ header: "Pitch" })
            items.push({ name: "playlistEditPitch", label: "Edit pitch…", command: "pitch.edit", argument: "", on: canPitch })
            // A greyed entry says why, where the operator reads it.
            if (!canPitch && pitchWhy.length > 0)
                items.push({ name: "playlistPitchWhy", note: true, label: pitchWhy })
        }
        items.push({ header: "Playlists" })
        for (let i = 0; i < names.length; ++i) {
            const n = names[i]
            items.push({ name: "playlistChoose" + i, label: (n === active ? "✓  " : "     ") + n,
                         command: "track.playlist_choose", argument: n, on: true })
        }
        return items
    }

    onChosen: (entry) => {
        close()
        if (entry.command === "pitch.edit") shell.invoke("pitch.edit", -1)
        else if (entry.command === "stems") { if (stemSplitLoader && stemSplitLoader.item) stemSplitLoader.item.show() }
        else shell.invokeWith(entry.command, track, entry.argument)
    }
}
