// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's two right-click ways into the Pitch editor: on an audio
// region, and on an insert cell of a track header. The entry is first and,
// greyed, says why under it.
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

    // The region menu acts on the region under the pointer, which need not be
    // the selection's own: the controller is aimed at it while the menu is up.
    function showRegion(track, region, px, py) { present(track, region, "Edit pitch…", false, px, py) }
    function showInsert(track, px, py) { present(track, "", "Pitch Editor…", true, px, py) }
    function present(track, region, text, inserts, px, py) {
        label = text
        fromInserts = inserts
        pitchPanel.aimAt(region)
        why = pitchPanel.disabledReasonFor(track)
        show(px, py)
    }
    onVisibleChanged: if (!visible && pitchPanel !== null) pitchPanel.aimAt("")

    entries: {
        const items = [{ name: "pitchMenuOpen", label: label, command: "pitch.edit", on: why.length === 0 }]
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
        if (entry.command !== "pitch.edit") menu.mixRequested()
    }
}
