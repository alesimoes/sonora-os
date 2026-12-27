// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's right-click menu on a clip: the everyday clip commands,
// each the one its key sends, then the Pitch editor. The same menu opens on an
// insert cell of a track header with the Pitch editor alone. Greyed, that
// entry says why under it.
import QtQuick
import Sonora

MenuPopup {
    id: menu
    objectName: "pitchMenu"
    panelName: "pitchMenuPanel"
    property var pitchPanel: null
    property string label
    property string why
    // On an insert cell: the plug-ins are edited in the Mix window.
    property bool fromInserts: false
    signal mixRequested()
    // A clip command was picked; the window runs it as the Edit menu's row.
    signal commandChosen(string command)
    required property var session

    // The region menu acts on the region under the pointer, which need not be
    // the selection's own: the controller is aimed at it while the menu is up.
    function showRegion(track, region, px, py) { present(track, region, "Edit pitch…", false, px, py) }
    function showInsert(track, px, py) { present(track, "", "Pitch Editor…", true, px, py) }
    function present(track, region, text, inserts, px, py) {
        label = text
        fromInserts = inserts
        if (pitchPanel !== null) {
            pitchPanel.aimAt(region)
            why = pitchPanel.disabledReasonFor(track)
        }
        show(px, py)
    }
    onVisibleChanged: if (!visible && pitchPanel !== null) pitchPanel.aimAt("")

    readonly property var clipEntries: [
        { name: "clipMenuCut", label: "Cut", command: "edit.cut", on: true },
        { name: "clipMenuCopy", label: "Copy", command: "edit.copy", on: true },
        { name: "clipMenuPaste", label: "Paste", command: "edit.paste", on: session.canPaste },
        { name: "clipMenuDuplicate", label: "Duplicate", command: "edit.duplicate", on: true },
        { name: "clipMenuRepeat", label: "Repeat…", command: "edit.repeat", on: true },
        { name: "clipMenuClear", label: "Clear", command: "edit.clear", on: true },
        { header: "Clip" },
        { name: "clipMenuSeparate", label: "Separate", command: "edit.separate_at_selection", on: true },
        { name: "clipMenuHeal", label: "Heal Separation", command: "edit.heal_separation", on: true },
        { name: "clipMenuMute", label: "Mute Clip", command: "clip.toggle_mute", on: true },
        { name: "clipMenuFades", label: "Fades…", command: "edit.fades", on: true },
        { name: "clipMenuGain", label: "Clip Gain…", command: "clip.gain", on: true },
        { name: "clipMenuWarp", label: "Warp and Follow…", command: "clip.warp", on: true },
        { name: "clipMenuConsolidate", label: "Consolidate", command: "edit.consolidate", on: true },
        { name: "clipMenuGroup", label: "Group Clips", command: "clip.group", on: true },
        { name: "clipMenuUngroup", label: "Ungroup Clips", command: "clip.ungroup", on: true },
        { name: "clipMenuLoop", label: "Loop Clip…", command: "clip.loop", on: true },
        { name: "clipMenuRename", label: "Rename…", command: "region.rename", on: true },
        { name: "clipMenuColour", label: "Colour…", command: "region.colour", on: true }
    ]
    entries: {
        const items = fromInserts ? [] : clipEntries.slice()
        if (pitchPanel === null) return items
        if (!fromInserts) items.push({ header: "Pitch" })
        items.push({ name: "pitchMenuOpen", label: label, command: "pitch.edit", on: why.length === 0 })
        if (why.length > 0) items.push({ name: "pitchMenuWhy", note: true, label: why })
        if (fromInserts) items.push({ name: "pitchMenuMix", label: "Plugins in Mix", on: true })
        return items
    }

    onChosen: (entry) => {
        // A greyed entry does nothing: pitch.edit would open whatever region
        // is selected, on another track.
        if (entry.on === false) return
        // Sent before the menu closes: closing ends the aim.
        if (entry.command === "pitch.edit") shell.invoke("pitch.edit", -1)
        close()
        // After the menu let go of the keyboard: a command may open a dialog
        // that takes it.
        if (entry.name === "pitchMenuMix") menu.mixRequested()
        else if (entry.command !== "pitch.edit") menu.commandChosen(entry.command)
    }
}
