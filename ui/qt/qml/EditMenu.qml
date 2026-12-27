// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit menu. Every row sends the command its key sends, through the same
// router, so the menu and the keyboard cannot disagree; the key is shown on
// the row. The long groups (selection, clip, samples, tempo, automation, windows) live in
// submenus so the top level fits a 1080 px screen without scrolling.
import QtQuick
import Sonora

Item {
    id: menu
    objectName: "editMenu"
    required property var shell
    required property var session
    signal commandChosen(string command)
    visible: false
    z: 10

    function show(px, py) {
        main.x = Math.min(px, menu.width - main.width - Theme.space2)
        main.y = py + Theme.space1
        sub.visible = false
        visible = true
        main.forceActiveFocus()
    }
    function close() {
        sub.visible = false
        visible = false
    }
    function choose(entry) {
        close()
        commandChosen(entry.command)
    }
    function openSub(entry, row) {
        sub.entries = submenus[entry.submenu]
        sub.owner = entry.submenu
        const p = row.mapToItem(menu, 0, 0)
        const right = main.x + main.width - 2
        sub.x = right + sub.width <= menu.width ? right : main.x - sub.width + 2
        sub.y = Math.max(Theme.space2, Math.min(p.y - Theme.space1, menu.height - sub.height - Theme.space2))
        sub.visible = true
    }
    // While open the menu owns the keyboard, as a desktop menu does: the
    // profile's keys come back the moment it closes.
    onVisibleChanged: shell.setTextEntry(visible)

    readonly property var submenus: ({
        selection: [
            { name: "editTrimToSelection", label: "Trim to Selection", command: "edit.trim_to_selection", on: true },
            { name: "editInsertSilence", label: "Insert Silence", command: "edit.insert_silence", on: true },
            { name: "editToggleSnap", label: menu.session.snapOn ? "Snap to Grid: On" : "Snap to Grid: Off", command: "edit.toggle_snap", on: true },
            { header: "Move the cursor" },
            { name: "editNextClipBoundary", label: "Next Clip Boundary", command: "edit.cursor_next_clip_boundary", on: true },
            { name: "editPrevClipBoundary", label: "Previous Clip Boundary", command: "edit.cursor_prev_clip_boundary", on: true },
            { header: "Extend selection" },
            { name: "editExtendNext", label: "To Next Clip Boundary", command: "edit.extend_next_clip_boundary", on: true },
            { name: "editExtendPrev", label: "To Previous Clip Boundary", command: "edit.extend_prev_clip_boundary", on: true },
            { name: "editExtendStart", label: "To Session Start", command: "edit.extend_to_start", on: true },
            { name: "editExtendEnd", label: "To Session End", command: "edit.extend_to_end", on: true }
        ],
        clip: [
            { name: "editRenameRegion", label: "Rename Region…", command: "region.rename", on: true },
            { name: "editRegionColour", label: "Region Colour…", command: "region.colour", on: true },
            { name: "editMuteClip", label: "Mute Clip", command: "clip.toggle_mute", on: true },
            { name: "editWarp", label: "Warp and Follow…", command: "clip.warp", on: true },
            { name: "editFades", label: "Fades…", command: "edit.fades", on: true },
            { name: "editClipGain", label: "Clip Gain…", command: "clip.gain", on: true },
            { name: "editClipGainLine", label: "Clip Gain Line on Clips", command: "view.clip_gain_line", on: true },
            { name: "editVocalPitch", label: "Edit Vocal Pitch…", command: "pitch.edit", on: true },
            { header: "Group and loop" },
            { name: "editGroupClips", label: "Group Clips", command: "clip.group", on: true },
            { name: "editUngroupClips", label: "Ungroup Clips", command: "clip.ungroup", on: true },
            { name: "editLoopClip", label: "Loop Clip…", command: "clip.loop", on: true },
            { name: "editUnloopClip", label: "Unloop Clip", command: "clip.unloop", on: true },
            { name: "editMoveRangeDown", label: "Move Range to Track Below", command: "edit.move_range_down", on: true },
            { name: "editMoveRangeUp", label: "Move Range to Track Above", command: "edit.move_range_up", on: true },
            { name: "editCopyRangeDown", label: "Copy Range to Track Below", command: "edit.copy_range_down", on: true },
            { name: "editCopyRangeUp", label: "Copy Range to Track Above", command: "edit.copy_range_up", on: true }
        ],
        samples: [
            { name: "editSampleRepair", label: "Repair", command: "sample.repair", on: true },
            { name: "editSampleSilence", label: "Silence", command: "sample.silence", on: true },
            { name: "editSampleReverse", label: "Reverse", command: "sample.reverse", on: true },
            { name: "editSampleInvert", label: "Invert", command: "sample.invert", on: true },
            { name: "editSampleFadeIn", label: "Fade In", command: "sample.fade_in", on: true },
            { name: "editSampleFadeOut", label: "Fade Out", command: "sample.fade_out", on: true }
        ],
        tempo: [
            { name: "editTempo", label: "Tempo…", command: "tempo.edit", on: true },
            { name: "editTempoUndo", label: "Undo Tempo", command: "tempo.undo", on: true },
            { name: "editTempoRedo", label: "Redo Tempo", command: "tempo.redo", on: true },
            { name: "editTempoTrack", label: "Tempo Track", command: "tempo.track", on: true },
            { name: "editSessionKey", label: "Session Key…", command: "session.key", on: true }
        ],
        automation: [
            { name: "editWriteSelection", label: "Write to Selection", command: "automation.write_selection", on: true },
            { name: "editSnapshotAutomation", label: "Snapshot", command: "automation.snapshot", on: true },
            { name: "editAutomationDip", label: "Automation Dip…", command: "automation.dip", on: true },
            { name: "editAutomationDipRepeat", label: "Repeat Automation Dip", command: "automation.dip.repeat", on: true },
            { name: "editEventList", label: "Automation Event List", command: "window.event_list", on: true }
        ],
        windows: [
            { name: "editMemoryLocations", label: "Memory Locations", command: "window.memory_locations", on: true },
            { name: "editGroupsList", label: "Groups List", command: "window.groups_list", on: true },
            { name: "editLoops", label: "Loops", command: "window.loops", on: true },
            { name: "editStepSequencer", label: "Step Sequencer", command: "window.step_sequencer", on: true }
        ]
    })

    MouseArea {
        anchors.fill: parent
        onClicked: menu.close()
    }
    MenuList {
        id: main
        objectName: "editMenuPanel"
        maxHeight: menu.height - y - Theme.space2
        shortcutFor: (c) => { menu.shell.profileName; return menu.shell.keyFor(c) }
        entries: [
            { header: "Undo" },
            { name: "editUndo", label: menu.session.undoText, command: "edit.undo", on: menu.session.canUndo },
            { name: "editRedo", label: menu.session.redoText, command: "edit.redo", on: menu.session.canRedo },
            { name: "editUndoHistory", label: "Undo History", command: "window.undo_history", on: true },
            { header: "Clipboard" },
            { name: "editCut", label: "Cut", command: "edit.cut", on: true },
            { name: "editCopy", label: "Copy", command: "edit.copy", on: true },
            { name: "editPaste", label: "Paste", command: "edit.paste", on: menu.session.canPaste },
            { name: "editClear", label: "Clear", command: "edit.clear", on: true },
            { name: "editClearTrackAutomation", label: "Clear All Automation on Track", command: "automation.clear_track", on: true },
            { name: "editDuplicate", label: "Duplicate", command: "edit.duplicate", on: true },
            { name: "editRepeat", label: "Repeat…", command: "edit.repeat", on: true },
            { header: "Selection and time" },
            { name: "editSelectAll", label: "Select All", command: "edit.select_all", on: true },
            { name: "editSelectionMenu", label: "Selection", submenu: "selection" },
            { name: "editInsertTime", label: "Insert Time", command: "edit.insert_time", on: true },
            { name: "editDeleteTime", label: "Delete Time", command: "edit.delete_time", on: true },
            { name: "editRemoveUnusedTracks", label: "Remove Unused Tracks…", command: "edit.remove_unused_tracks", on: !menu.shell.recording },
            { header: "Clips and samples" },
            { name: "editClipMenu", label: "Clip", submenu: "clip" },
            { name: "editSamplesMenu", label: "Selected Samples", submenu: "samples" },
            { name: "editTempoMenu", label: "Tempo and Key", submenu: "tempo" },
            { header: "Markers, automation and analysis" },
            { name: "editNewMarker", label: "New Marker…", command: "marker.add", on: true },
            { name: "editAutomationMenu", label: "Automation", submenu: "automation" },
            { name: "editWindowsMenu", label: "Windows", submenu: "windows" },
            { name: "editSyncTracks", label: "Sync Tracks…", command: "edit.sync_tracks", on: true }
        ]
        onTriggered: (entry) => menu.choose(entry)
        onSubmenuRequested: (entry, row) => {
            menu.openSub(entry, row)
            if (!row.hovered) sub.forceActiveFocus()
        }
        onCloseRequested: menu.close()
        onCurrentIndexChanged: {
            const e = entries[currentIndex]
            if (sub.visible && (e === undefined || e.submenu !== sub.owner)) {
                sub.visible = false
                main.forceActiveFocus()
            }
        }
    }
    MenuList {
        id: sub
        objectName: "editSubmenu"
        property string owner
        visible: false
        z: 1
        maxHeight: menu.height - Theme.space2 * 2
        shortcutFor: main.shortcutFor
        onTriggered: (entry) => menu.choose(entry)
        onCloseRequested: menu.close()
        onBackRequested: { visible = false; main.forceActiveFocus() }
        onVisibleChanged: if (visible) currentIndex = -1
    }
}
