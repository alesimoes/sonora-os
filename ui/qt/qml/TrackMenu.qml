// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track menu (ADR-0023), in the Edit menu's layout, on the selected
// tracks: each item sends the command its key sends, and the ones that can
// act on several tracks do (one rule, track_selection_targets.h). The first
// line says how many. "Process Selection With" is a submenu of the selected
// track's active inserts, read when it opens.
import QtQuick
import Sonora

MenuPopup {
    id: menu
    objectName: "trackMenu"
    panelName: "trackMenuPanel"
    submenuName: "processWithMenu"
    required property SessionModel session
    // "Monitor loudness": AS Loudness on this track (ADR-0354); the host opens it.
    signal monitorLoudnessRequested(int track)

    // The track whose name was right-clicked: the reference state of Mute, Solo
    // and Record Arm (every selected track is set to the opposite of its state).
    // -1 from the toolbar button: the first selected track is the reference.
    property int clickedTrack: -1
    // Not reset on close: an item reads `reference` after the menu has closed.
    // The toolbar's button opens it through showOn(x, y, -1).
    function showOn(px, py, track) {
        clickedTrack = track
        show(px, py)
    }
    readonly property int reference: clickedTrack >= 0 && session.selectedTracks.indexOf(clickedTrack) >= 0
                                     ? clickedTrack : session.selectedTrack

    // The selected track's active, non-bypassed inserts (ADR-0087).
    property var inserts: []
    onSubmenuOpening: inserts = session.selectedTrackInserts()
    submenus: ({
        processWith: inserts.length === 0
            ? [{ note: true, compact: true, name: "processWithNone", label: "No active plug-in on this track" }]
            : inserts.map((ins, i) => ({ name: "processWith" + i, label: ins.name, insert: ins.id, on: true }))
    })

    entries: {
        const sel = session.selectedTrack
        const n = session.trackCount
        const frozen = session.selectedTrackFrozen
        const render = shell.renderAvailable && !shell.renderRunning
        // ADR-0279: offered only by an engine announcing track.stereo_combine;
        // reading the selection too, since the fold follows it.
        const nSel = session.selectedTracks.length
        const multi = nSel > 1
        const one = !multi
        const fold = nSel > 0 ? session.stereoFold : ""
        const foldItems = !shell.stereoCombineAvailable ? [] : [
            { name: "trackCombineStereo", label: "Combine to Stereo", command: "track.combine_stereo", fold: "combine", on: fold === "combine" },
            { name: "trackSplitMono", label: "Split to Mono", command: "track.split_mono", fold: "split", on: fold === "split" }
        ]
        // Dependency on the group tags: the entries follow a group made or switched off.
        const tagged = session.trackGroupTags.length
        // A track in a group that is on can be changed alone, as Ctrl+Shift does on a strip.
        const aloneItems = sel >= 0 && tagged >= 0 && session.inActiveGroup(menu.reference) ? [
            { name: "trackMuteAlone", label: "Mute This Track Only", command: "track.toggle_mute", alone: "mute", reference: true, on: true },
            { name: "trackSoloAlone", label: "Solo This Track Only", command: "track.toggle_solo", alone: "solo", reference: true, on: true },
            { name: "trackArmAlone", label: "Record Arm This Track Only", command: "track.toggle_arm", alone: "arm", reference: true, on: true }
        ] : []
        const names = session.trackNames
        const title = multi ? nSel + " tracks selected"
                            : (sel >= 0 && sel < names.length ? names[sel] : "No track selected")
        const hidden = typeof trackViews !== "undefined" && trackViews !== null ? trackViews.hiddenCount : 0
        const bounceOn = sel >= 0 && shell.bounceSourceAvailable
        const notes = (multi ? [{ name: "trackMultiNote", note: true, label: "Rename, Move, Freeze, Commit and Process work on one track at a time." }] : [])
            .concat(sel >= 0 && !shell.bounceSourceAvailable
                    ? [{ name: "trackBounceNote", note: true, label: "This engine bounces the mix only." }] : [])
        return [
            { name: "trackMenuHeader", note: true, compact: true, label: title },
            { header: "Tracks" },
            { name: "trackNew", label: "New…", command: "track.new", on: true },
            { name: "trackDuplicate", label: "Duplicate", command: "track.duplicate", on: sel >= 0 }
        ].concat(foldItems, [
            { name: "trackDelete", label: "Delete", command: "track.delete", on: sel >= 0 },
            { header: "Name and view" },
            { name: "trackRename", label: "Rename…", command: "track.rename", needsOne: true, on: sel >= 0 && one },
            { name: "trackColourItem", label: "Colour…", command: "track.colour", on: sel >= 0 },
            { name: "trackGroup", label: "Group…", command: "group.new", on: multi },
            { name: "trackHide", label: "Hide", command: "track.hide", on: sel >= 0 },
            { name: "trackShowAll", label: "Show All Tracks", command: "track.show_all", on: hidden > 0 },
            { header: "State" },
            { name: "trackMute", label: "Mute", command: "track.toggle_mute", reference: true, on: sel >= 0 },
            { name: "trackSolo", label: "Solo", command: "track.toggle_solo", reference: true, on: sel >= 0 },
            { name: "trackArm", label: "Record Arm", command: "track.toggle_arm", arm: true, reference: true, on: sel >= 0 }
        ], aloneItems, [
            { header: "Order" },
            { name: "trackMoveUp", label: "Move Up", command: "track.move_up", needsOne: true, on: sel > 0 && one },
            { name: "trackMoveDown", label: "Move Down", command: "track.move_down", needsOne: true, on: sel >= 0 && sel < n - 1 && one },
            { header: "Monitor and bounce" },
            { name: "trackMonitorLoudness", label: "Monitor loudness", monitor: true, needsOne: true, on: sel >= 0 && one },
            { name: "trackBounceTracks", label: "Bounce Tracks…", command: "window.bounce", argument: "tracks", on: bounceOn },
            { header: "Render" },
            { name: "trackFreeze", label: "Freeze", command: "track.freeze", render: "freeze", needsOne: true, on: render && sel >= 0 && !frozen && one },
            { name: "trackCommit", label: "Commit", command: "track.commit", render: "commit", needsOne: true, on: render && sel >= 0 && !frozen && one },
            { name: "trackUnfreeze", label: "Unfreeze", command: "track.unfreeze", render: "unfreeze", needsOne: true, on: render && frozen && one },
            { name: "trackProcess", label: "Process Selection", command: "track.process_selection", render: "process", needsOne: true, on: render && sel >= 0 && !frozen && one },
            // ADR-0087: one chosen insert, offered only by an engine that renders it.
            { name: "trackProcessWith", label: "Process Selection With", submenu: "processWith", needsOne: true,
              on: render && shell.renderInsertAvailable && sel >= 0 && !frozen && session.rangeOnSelectedTrack && one }
        ], notes)
    }

    function renderBlock(what) {
        const name = session.trackNames[session.selectedTrack]
        if (!shell.renderAvailable) return "This engine cannot render tracks; nothing was rendered."
        if (shell.renderRunning) return "A render is already running; cancel it or wait for it."
        return what === "unfreeze" ? name + " is not frozen, so there is nothing to unfreeze."
                                   : name + " is frozen; unfreeze it first."
    }

    onChosen: (entry) => {
        // A pick in the insert submenu: sent before the menus close, since
        // closing them ends the delegate.
        if (entry.insert !== undefined) {
            session.renderInPlace("process", entry.insert)
            close()
            return
        }
        // Dimmed for the count or the engine: a click says nothing. A render
        // of the one selected track says why it cannot start.
        const explained = entry.render && session.selectedTracks.length === 1
        if (entry.on === false && !explained && (entry.monitor === true || entry.needsOne === true
                                   || entry.name === "trackBounceTracks")) return
        close()
        // Dimmed because a render cannot start now: a click says why, held.
        if (entry.render && entry.on === false) { session.refuseRender(renderBlock(entry.render)); return }
        if (entry.monitor === true) { monitorLoudnessRequested(reference); return }
        if (entry.fold) { session.foldStereo(entry.fold); return }
        if (entry.alone === "arm") {
            shell.armClick(reference, Qt.ControlModifier | Qt.ShiftModifier, [])
            return
        }
        if (entry.alone) { session.toggleAlone(entry.alone, reference); return }
        // A render names the track and its range from the selection.
        if (entry.render) session.renderInPlace(entry.render)
        else if (entry.argument) shell.invokeWith(entry.command, -1, entry.argument)
        // Every selected track takes the opposite of the clicked one's state.
        else if (entry.arm && session.selectedTracks.length > 1)
            shell.armClick(reference, Qt.ShiftModifier, session.selectedTracks)
        else shell.invoke(entry.command, entry.reference === true ? reference : -1)
    }
}
