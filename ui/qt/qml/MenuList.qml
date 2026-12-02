// SPDX-License-Identifier: GPL-3.0-or-later
//
// A drop-down menu panel built from data, for any of the window's menus.
// Entries:
//   { header: "Clipboard" }                          a small section title
//   { name, label, command, on }                     a command row
//   { name, label, submenu: "samples" }              opens a submenu
//   { note: true, name, label, compact }             a line of text, not a row
// Rows carry `name` as their objectName so tests and help can find them.
// The list scrolls only when the window is shorter than the menu.
// Keys: Up/Down move, Return/Enter act, Right opens a submenu, Left/Esc
// close, a letter jumps to the next row starting with it.
import QtQuick
import Sonora

Rectangle {
    id: list
    property var entries: []
    // function(command) -> the profile's chord as written, or "".
    property var shortcutFor: null
    property real maxHeight: 10000
    property int currentIndex: -1
    signal triggered(var entry)
    signal submenuRequested(var entry, Item row)
    signal closeRequested()
    signal backRequested()

    width: 260
    // The height the whole list wants: hosts place the panel with it.
    readonly property real fullHeight: column.implicitHeight + 2 * Theme.space1
    height: Math.max(60, Math.min(fullHeight, maxHeight))
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong

    function selectable(i) {
        const e = entries[i]
        return e !== undefined && e.header === undefined && e.note !== true && e.label !== undefined
    }
    function step(dir) {
        const n = entries.length
        let i = currentIndex
        for (let k = 0; k < n; ++k) {
            i = (i + dir + n) % n
            if (selectable(i)) { currentIndex = i; return }
        }
    }
    function rowAt(i) { return i >= 0 && i < rows.count ? rows.itemAt(i).row : null }
    function activate(i) {
        if (!selectable(i)) return
        const e = entries[i]
        currentIndex = i
        if (e.submenu !== undefined) submenuRequested(e, rowAt(i))
        else triggered(e)
    }
    function jump(letter) {
        const n = entries.length
        let i = currentIndex
        for (let k = 0; k < n; ++k) {
            i = (i + 1) % n
            if (selectable(i) && entries[i].label.toLowerCase().startsWith(letter)) {
                currentIndex = i
                return
            }
        }
    }
    // "ctrl+shift+s" -> "Ctrl+Shift+S": the file's spelling, as a label.
    function pretty(spec) {
        if (!spec) return ""
        return spec.split("+").map(p => p.length <= 1 ? p.toUpperCase()
                                                      : p.charAt(0).toUpperCase() + p.slice(1)).join("+")
    }
    function ensureVisible(i) {
        const r = rowAt(i)
        if (!r) return
        const y = r.parent.y
        if (y < flick.contentY) flick.contentY = y
        else if (y + r.height > flick.contentY + flick.height)
            flick.contentY = y + r.height - flick.height
    }
    onCurrentIndexChanged: ensureVisible(currentIndex)
    onVisibleChanged: if (visible) { currentIndex = -1; flick.contentY = 0 }

    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)
    Keys.onReturnPressed: activate(currentIndex)
    Keys.onEnterPressed: activate(currentIndex)
    Keys.onEscapePressed: closeRequested()
    Keys.onLeftPressed: backRequested()
    Keys.onRightPressed: {
        if (selectable(currentIndex) && entries[currentIndex].submenu !== undefined)
            activate(currentIndex)
    }
    Keys.onPressed: (event) => {
        if (event.text.length === 1 && /[A-Za-z0-9]/.test(event.text)) {
            jump(event.text.toLowerCase())
            event.accepted = true
        }
    }

    MouseArea { anchors.fill: parent }  // a click between rows does not fall through

    Flickable {
        id: flick
        objectName: list.objectName.length > 0 ? list.objectName + "Flick" : ""
        anchors { fill: parent; margins: Theme.space1 }
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: column
            width: flick.width
            Repeater {
                id: rows
                model: list.entries
                Item {
                    id: slot
                    required property var modelData
                    required property int index
                    readonly property bool isHeader: modelData.header !== undefined
                    readonly property bool isNote: modelData.note === true
                    property alias row: menuRow
                    width: column.width
                    height: isHeader ? (index === 0 ? 18 : 25) : (isNote ? (modelData.compact === true ? 24 : 40) : 24)
                    Rectangle {
                        visible: slot.isHeader && slot.index > 0
                        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 3 }
                        height: 1
                        color: Theme.borderSubtle
                    }
                    Text {
                        visible: slot.isHeader
                        anchors { left: parent.left; leftMargin: Theme.space2; bottom: parent.bottom; bottomMargin: 2 }
                        text: slot.isHeader ? slot.modelData.header.toUpperCase() : ""
                        color: Theme.textTertiary
                        font.pixelSize: Theme.textOverline
                        font.family: Theme.fontFamily
                        font.letterSpacing: 0.8
                    }
                    Text {
                        visible: slot.isNote
                        // Only a note carries the name: a row has its own.
                        objectName: slot.isNote ? (slot.modelData.name || "") : ""
                        anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                        text: slot.isNote ? slot.modelData.label : ""
                        wrapMode: Text.WordWrap
                        elide: Text.ElideRight
                        maximumLineCount: 2
                        verticalAlignment: Text.AlignVCenter
                        color: Theme.textSecondary
                        font.pixelSize: Theme.textSmall
                        font.family: Theme.fontFamily
                    }
                    MenuRow {
                        id: menuRow
                        objectName: slot.isHeader || slot.isNote ? "" : (slot.modelData.name || "")
                        visible: !slot.isHeader && !slot.isNote
                        anchors.fill: parent
                        text: slot.isHeader || slot.isNote ? "" : slot.modelData.label
                        submenu: slot.modelData.submenu !== undefined
                        available: slot.modelData.on !== false
                        current: list.currentIndex === slot.index
                        shortcut: slot.isHeader || slot.isNote || !slot.modelData.command || slot.modelData.submenu !== undefined || !list.shortcutFor ? ""
                                  : list.pretty(list.shortcutFor(slot.modelData.command))
                        onEntered: {
                            list.currentIndex = slot.index
                            if (menuRow.submenu) list.activate(slot.index)
                        }
                        onClicked: list.activate(slot.index)
                    }
                }
            }
        }
    }
}
