// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shell every top-bar menu shares with the Edit menu's layout: a click
// catcher over the window, one MenuList for the top level and one for a
// submenu, the profile's key on each row, a height capped to the window
// (the list scrolls), and the keyboard: while open the menu owns the keys,
// as a desktop menu does, and the profile's keys come back when it closes.
// A concrete menu (FileMenu, TrackMenu, SetupMenu) supplies the entries and
// decides what a chosen row does; this file knows nothing of commands.
import QtQuick
import Sonora

Item {
    id: menu
    required property var shell
    property var entries: []
    // name -> entries, for rows carrying `submenu: name`.
    property var submenus: ({})
    property string panelName
    property string submenuName
    // Asked before a submenu opens, so its entries can be read fresh.
    signal submenuOpening(string name)
    signal chosen(var entry)
    visible: false
    z: 10

    property alias panel: main
    property alias submenuPanel: sub

    function show(px, py) {
        main.x = Math.max(Theme.space2, Math.min(px, menu.width - main.width - Theme.space2))
        // A tall menu starts higher rather than running off the bottom.
        main.y = Math.max(Theme.space2, Math.min(py + Theme.space1,
                                                  menu.height - main.fullHeight - Theme.space2))
        sub.visible = false
        visible = true
        main.forceActiveFocus()
    }
    function close() {
        sub.visible = false
        visible = false
    }
    function openSub(entry, row) {
        submenuOpening(entry.submenu)
        sub.entries = submenus[entry.submenu] || []
        sub.owner = entry.submenu
        const p = row.mapToItem(menu, 0, 0)
        const right = main.x + main.width - 2
        sub.x = right + sub.width <= menu.width ? right : main.x - sub.width + 2
        sub.y = Math.max(Theme.space2, Math.min(p.y - Theme.space1, menu.height - sub.height - Theme.space2))
        sub.visible = true
    }
    onVisibleChanged: shell.setTextEntry(visible)

    MouseArea {
        anchors.fill: parent
        onClicked: menu.close()
    }
    MenuList {
        id: main
        objectName: menu.panelName
        maxHeight: menu.height - y - Theme.space2
        entries: menu.entries
        shortcutFor: (c) => {
            if (!c) return ""
            menu.shell.profileName   // re-read the key when the profile changes
            return menu.shell.keyFor(c)
        }
        onTriggered: (entry) => menu.chosen(entry)
        onSubmenuRequested: (entry, row) => {
            // A dimmed submenu row stays shut, as a dimmed command row does nothing.
            if (entry.on === false) return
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
        objectName: menu.submenuName
        property string owner
        visible: false
        z: 1
        maxHeight: menu.height - Theme.space2 * 2
        shortcutFor: main.shortcutFor
        onTriggered: (entry) => menu.chosen(entry)
        onCloseRequested: menu.close()
        onBackRequested: { visible = false; main.forceActiveFocus() }
        onVisibleChanged: if (visible) currentIndex = -1
    }
}
