// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Setup menu, in the Edit menu's layout: the toolbar's Setup button opens
// it over either window. The floating windows it opens are the loaders
// Main.qml owns, handed in as properties. Each row is named for the old
// button it replaces, so tests and help find it where it always was.
import QtQuick
import Sonora

MenuPopup {
    id: menu
    objectName: "setupMenu"
    panelName: "setupMenuPanel"
    property var io: null
    required property var syncLoader
    required property var interfacesLoader
    required property var assistantLoader
    // AS Loudness (ADR-0354): toggled by its Loader's `active`.
    required property var loudnessMonitorLoader
    property var about: null
    // Listen on Phone (ADR-0361); null, or no helper installed: no row.
    property var phone: null

    // Rows an engine or build does not offer are left out, as before.
    entries: {
        const windows = [
            { name: "setupLatency", label: "Latency…", command: "window.latency", on: true }
        ]
        if (syncLoader.active)
            windows.push({ name: "setupSync", label: "Sync…", action: "sync", on: true })
        if (interfacesLoader.active)
            windows.push({ name: "setupInterfaces", label: "Interfaces…", action: "interfaces", on: true })
        windows.push({ name: "setupIo", label: "I/O Setup…", action: "io", on: io !== null })
        if (phone !== null && phone.available)
            windows.push({ name: "setupPhone", label: "Listen on Phone…", action: "phone", on: true })
        const assistants = []
        if (assistantLoader.active)
            assistants.push({ name: "setupMixAssistant", label: "Mix Assistant…", action: "assistant", on: true })
        if (typeof mixAgent !== "undefined")
            assistants.push({ name: "setupMixAgent", label: "Mix Agent…", action: "agent", on: true })
        assistants.push({ name: "setupLoudnessMonitor", label: "AS Loudness…", action: "loudness", on: true })
        return [{ header: "Windows" }].concat(windows, [{ header: "Assistants" }], assistants, [
            { header: "Application" },
            { name: "setupPreferences", label: "Preferences…", command: "window.preferences", on: true },
            { name: "setupWindowConfigs", label: "Window Configurations…", command: "window.configurations", on: true },
            { name: "setupAbout", label: "About Sonora…", action: "about", on: true }
        ])
    }

    onChosen: (entry) => {
        close()
        if (entry.command !== undefined) { shell.invoke(entry.command, -1); return }
        switch (entry.action) {
        case "sync": syncLoader.item.sync.toggleOpen(); break
        case "interfaces": interfacesLoader.item.ifaces.toggleOpen(); break
        case "assistant": assistantLoader.item.assistant.toggleOpen(); break
        case "agent": mixAgent.toggleOpen(); break
        case "loudness": loudnessMonitorLoader.active = !loudnessMonitorLoader.active; break
        case "io":
            if (io !== null) io.open = true
            else shell.say("I/O Setup is not wired in this window")
            break
        case "about": about.open = true; break
        case "phone": phone.open = true; break
        }
    }
}
