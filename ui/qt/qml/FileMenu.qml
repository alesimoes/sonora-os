// SPDX-License-Identifier: GPL-3.0-or-later
//
// The File menu, in the Edit menu's layout. Save, Save As and Save Copy In
// send what their keys send; Open, New Session and Import Session are the
// panels the host shows, so the menu only says which command was chosen.
import QtQuick
import Sonora

MenuPopup {
    id: menu
    objectName: "fileMenu"
    panelName: "fileMenuPanel"
    signal commandChosen(string command)
    property var unusedMedia: null

    // Left out for an engine that cannot remove unused audio (ADR-0358).
    readonly property var diskEntries: unusedMedia !== null && unusedMedia.available ? [
        { header: "Disk space" },
        { name: "fileRemoveUnusedAudio", label: "Remove Unused Audio…", command: "session.remove_unused_audio", on: !shell.recording },
        { name: "fileSessionTrash", label: "Session Trash…", command: "window.session_trash", on: !shell.recording }
    ] : []

    entries: [
        { header: "Session" },
        { name: "fileNewSession", label: "New Session…", command: "new", on: true },
        { name: "fileOpen", label: "Open…", command: "open", on: true },
        { name: "fileNewFromTemplate", label: "New from Template…", command: "app.new_from_template", on: true },
        { header: "Save" },
        { name: "fileSave", label: "Save", command: "app.save", on: true },
        { name: "fileSaveAs", label: "Save As…", command: "app.save_as", on: true },
        { name: "fileSaveCopyIn", label: "Save Copy In…", command: "app.save_copy_in", on: true },
        { name: "fileSaveAsTemplate", label: "Save as Template…", command: "app.save_as_template", on: true },
        { header: "Import and export" },
        { name: "fileImportAudio", label: "Import Audio…", command: "session.import_audio", on: true },
        { name: "fileImportSession", label: "Import Session…", command: "import_session", on: true },
        { name: "fileBounceMix", label: "Bounce Mix…", command: "window.bounce", on: true },
        { name: "fileDrumKits", label: "Drum Kits…", command: "window.drum_kits", on: true }
    ].concat(diskEntries)
    onChosen: (entry) => {
        close()
        commandChosen(entry.command)
    }
}
