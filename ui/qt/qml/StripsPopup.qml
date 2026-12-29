// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's Strips menu: every strip listed, hidden or not (ADR-0130).
// A track's row hides it in the Edit window too (ADR-0297): the window routes
// the key to the view model; a bus or VCA to the session model. The field at
// the top narrows the rows by name.
import QtQuick
import Sonora

Rectangle {
    id: stripsPopup
    // The Mix window, and the button the list opens under.
    required property var host
    required property Item opener
    objectName: "stripsPopup"
    visible: false
    z: 28
    width: 200
    height: Math.min(host.height - 40, popupColumn.implicitHeight + 2 * Theme.space1)
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    function toggle() {
        const p = opener.mapToItem(host, 0, opener.height)
        x = Math.max(Theme.space2, Math.min(p.x, host.width - width - Theme.space2))
        y = p.y + 2
        visible = !visible
    }
    // A closed list keeps no filter and no keyboard: the keys are the
    // profile's again.
    onVisibleChanged: {
        if (visible) return
        filterInput.focus = false
        filterInput.text = ""
    }
    readonly property bool filtering: filterInput.text.length > 0
    readonly property var matches: {
        const wanted = filterInput.text.toLowerCase()
        return rows.filter(r => r.label.toLowerCase().indexOf(wanted) >= 0)
    }
    readonly property bool hasBuses: rows.some(r => r.kind === "a")
    // Every matching row at once. The tracks go in one call, so that the
    // armed ones it may not hide are named in one notice.
    function setMatching(hidden) {
        const found = matches
        if (hidden && host.views !== null && found.some(r => r.kind === "t")) {
            const keep = []
            for (let i = 0; i < host.session.trackCount; ++i) {
                if (!host.isHidden("t" + i) && !found.some(r => r.key === "t" + i)) keep.push(i)
            }
            host.views.showOnlyHeld(keep)
        }
        for (const r of found) {
            if (!hidden || r.kind !== "t") host.setStripHidden(r.key, hidden)
        }
    }
    function showOnlyBuses() {
        host.setKindHidden("a", false)
        host.setKindHidden("v", true)
        if (host.views !== null) host.views.showOnlyHeld([])
    }
    function showOnlyTracks() {
        if (host.views !== null && host.views.hiddenCount > 0) host.views.showAllHeld()
        host.setKindHidden("a", true)
        host.setKindHidden("v", true)
    }
    readonly property var rows: {
        const out = []
        const names = host.session.trackNames
        for (let i = 0; i < names.length; ++i) out.push({ key: "t" + i, label: names[i], kind: "t" })
        const aux = host.sends !== null ? host.sends.auxes : []
        for (let a = 0; a < aux.length; ++a) {
            if (aux[a].implicit !== true) out.push({ key: "a" + a, label: aux[a].name, kind: "a" })
        }
        for (let v = 0; v < host.vcaList.length; ++v) out.push({ key: "v" + v, label: host.vcaList[v].name, kind: "v" })
        return out
    }
    Flickable {
        anchors { fill: parent; margins: Theme.space1 }
        clip: true
        contentHeight: popupColumn.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: popupColumn
            width: parent.width
            spacing: 2
            Rectangle {
                width: popupColumn.width
                height: 22
                radius: Theme.radiusSmall
                color: Theme.window
                border.color: filterInput.activeFocus ? Theme.accent : Theme.borderStrong
                TextInput {
                    id: filterInput
                    objectName: "stripsFilter"
                    anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: Theme.text
                    selectionColor: Theme.selectionFill
                    selectedTextColor: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    onActiveFocusChanged: stripsPopup.host.shell.setTextEntry(activeFocus)
                    Keys.onEscapePressed: {
                        if (text.length > 0) text = ""
                        else stripsPopup.visible = false
                    }
                }
                Text {
                    anchors { fill: filterInput }
                    verticalAlignment: Text.AlignVCenter
                    visible: filterInput.text.length === 0
                    text: "Filter by name"
                    color: Theme.textTertiary
                    font: filterInput.font
                }
            }
            Repeater {
                model: [{ k: true, name: "stripsHideMatching", label: "Hide matching" },
                        { k: false, name: "stripsShowMatching", label: "Show matching" }]
                SButton {
                    required property var modelData
                    objectName: modelData.name
                    visible: stripsPopup.filtering
                    available: stripsPopup.matches.length > 0
                    width: popupColumn.width; implicitHeight: 22; bold: false; fontPx: Theme.textSmall
                    text: modelData.label
                    onClicked: stripsPopup.setMatching(modelData.k)
                }
            }
            SButton {
                objectName: "stripsOnlyBuses"
                width: popupColumn.width; implicitHeight: 22; bold: false; fontPx: Theme.textSmall
                alignLeft: true
                text: "Show only buses"
                // With no bus to show this would empty the window.
                available: stripsPopup.hasBuses
                onClicked: stripsPopup.showOnlyBuses()
            }
            SButton {
                objectName: "stripsOnlyTracks"
                width: popupColumn.width; implicitHeight: 22; bold: false; fontPx: Theme.textSmall
                alignLeft: true
                text: "Show only tracks"
                onClicked: stripsPopup.showOnlyTracks()
            }
            Repeater {
                model: [{ k: "t", label: "All audio" }, { k: "a", label: "All aux buses" }, { k: "v", label: "All VCAs" }]
                SButton {
                    required property var modelData
                    objectName: "stripsKind_" + modelData.k
                    width: popupColumn.width; implicitHeight: 22; bold: false; fontPx: Theme.textSmall
                    alignLeft: true
                    text: modelData.label
                    readonly property bool allHidden: {
                        const mine = stripsPopup.rows.filter(r => r.kind === modelData.k)
                        return mine.length > 0 && mine.every(r => host.isHidden(r.key))
                    }
                    active: allHidden
                    onClicked: host.setKindHidden(modelData.k, !allHidden)
                }
            }
            SButton {
                objectName: "stripsShowAll"
                width: popupColumn.width; implicitHeight: 22; bold: false; fontPx: Theme.textSmall
                text: "Show all"
                available: host.hiddenCount > 0
                onClicked: host.showAll()
            }
            Repeater {
                model: stripsPopup.matches
                SButton {
                    required property var modelData
                    objectName: "stripsRow_" + modelData.key
                    width: popupColumn.width; implicitHeight: 22; bold: false; fontPx: Theme.textSmall
                    alignLeft: true
                    text: (host.isHidden(modelData.key) ? "Hidden  " : "Shown   ") + modelData.label
                    active: host.isHidden(modelData.key)
                    activeColour: Theme.caution
                    onClicked: host.setStripHidden(modelData.key, !host.isHidden(modelData.key))
                }
            }
            Text {
                visible: stripsPopup.filtering && stripsPopup.matches.length === 0
                text: "No strip has that name"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
            Text {
                text: "Master is always shown"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }
    }
}
