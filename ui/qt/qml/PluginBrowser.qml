// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plugin chooser, opened from an empty insert slot (or "Replace plugin"
// on a full one). Groups on the left (Dynamics, EQ, Reverb...; ADR-0249),
// each with how many plugins it has for the current search; search over name,
// vendor, group and category at the top; the list in the middle, under a
// heading per group. Only plugins that fit this track are listed: a mono
// track shows mono plugins. When some are left out for that, a line says how
// many and "Show all formats" lists them dimmed with the reason (wrong
// channel count, refused by the scan), so the operator learns why one is not
// there instead of wondering whether it was installed.
//
// Typing goes to the search field, which keeps the keyboard even after a
// click on a group or a button. Up and Down move the highlighted row, Return
// takes it (the footer names it), Ctrl+D stars or unstars it, Escape closes.
// A row that does not fit says why in a line that stays until dismissed.
//
// The star marks a favourite (the interface's own, ADR-0065 6) and
// "Favourites" lists only those; "Manage / Rescan" opens the plug-in manager
// over the chooser, where plug-ins are blocked, unblocked and rescanned.
import QtQuick
import Sonora

Item {
    id: browser
    required property ShellModel shell
    property InsertModel inserts: null
    property string category: ""
    // PluginManagerModel, as main() sets it on the view's context; null
    // where nothing did (a test that loads the chooser alone).
    readonly property var manager: typeof pluginManager !== "undefined" ? pluginManager : null
    // Kept from one opening to the next: an operator who works from
    // favourites finds them again.
    property bool favouritesOnly: false
    // A refusal the operator must read, held until dismissed.
    property string notice: ""

    function isFavourite(e) {
        return manager !== null && (manager.favouritesRevision, manager.favouriteAt(e.index))
    }
    // The search's result (and favourites, when on), before the group filter:
    // the group list counts from it.
    readonly property var baseEntries: {
        if (inserts === null || !visible) return []
        const all = (inserts.browserTrack, inserts.browse("", search.text))
        return favouritesOnly && manager !== null ? all.filter(e => isFavourite(e)) : all
    }
    readonly property var entries: category.length === 0
        ? baseEntries : baseEntries.filter(e => e.group === category)
    // Groups that have a result right now, in display order, with counts.
    readonly property var groupRows: {
        const counts = {}
        for (const e of baseEntries) counts[e.group] = (counts[e.group] || 0) + 1
        const names = inserts !== null ? inserts.categories : []
        return names.filter(n => counts[n] > 0).map(n => ({ name: n, count: counts[n] }))
    }
    // Plugins left out only because they do not fit this track.
    readonly property int hiddenCount: {
        if (inserts === null || !visible) return 0
        const idx = (inserts.browserTrack, inserts.hiddenIndexes(category, search.text))
        if (!favouritesOnly || manager === null) return idx.length
        return idx.filter(i => manager.favouriteAt(i)).length
    }
    readonly property int favouriteCount: {
        if (inserts === null || manager === null || !visible) return 0
        const all = (inserts.browserTrack, inserts.browse("", ""))
        return all.filter(e => isFavourite(e)).length
    }
    readonly property var current: list.currentIndex >= 0 && list.currentIndex < entries.length
                                   ? entries[list.currentIndex] : null

    onEntriesChanged: {
        notice = ""
        list.currentIndex = firstFitting()
    }
    // A group that has no result for this search is not left selected.
    onBaseEntriesChanged: {
        if (category.length > 0 && !groupRows.some(g => g.name === category)) category = ""
    }
    // The list rows live in their own scope, where `search` is not visible.
    function focusSearch() { search.forceActiveFocus() }
    onVisibleChanged: {
        if (visible) {
            category = ""
            notice = ""
            search.text = ""
            search.forceActiveFocus()
        } else {
            search.focus = false
            shell.setTextEntry(false)
            if (manager !== null) manager.closeManager()
        }
    }

    function firstFitting() {
        for (let i = 0; i < entries.length; ++i) {
            if (entries[i].refusal.length === 0) return i
        }
        return entries.length > 0 ? 0 : -1
    }
    function move(step) {
        if (entries.length === 0) return
        list.currentIndex = Math.max(0, Math.min(entries.length - 1, list.currentIndex + step))
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
    }
    // Takes the highlighted row; one that does not fit says why, held.
    function activate(e) {
        if (e === null) {
            notice = entries.length === 0 && search.text.length > 0
                     ? "No plugin matches \"" + search.text + "\"." : "There is no plugin to insert."
            return
        }
        if (e.refusal.length > 0) {
            notice = e.refusal
            return
        }
        inserts.choose(e.index)
    }
    function toggleCurrentFavourite() {
        if (manager !== null && current !== null) manager.toggleFavouriteAt(current.index)
    }

    // Behind the panel: dims the mixer, and a click on it closes.
    Rectangle {
        anchors.fill: parent
        color: Theme.shadow
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: browser.inserts.closeBrowser()
        }
    }

    // Back to the search field when the manager closes over the chooser.
    Connections {
        target: browser.manager
        function onOpenChanged() {
            if (browser.manager !== null && !browser.manager.open && browser.visible)
                search.forceActiveFocus()
        }
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space6, 760)
        height: Math.min(parent.height - 2 * Theme.space4, 560)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }  // a click inside does not close it

        Text {
            id: title
            anchors { left: parent.left; top: parent.top; margins: Theme.space4 }
            text: "Insert plugin"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
        }
        Text {
            anchors { left: title.right; leftMargin: Theme.space3; baseline: title.baseline
                      right: manageButton.left; rightMargin: Theme.space3 }
            elide: Text.ElideRight
            text: browser.inserts !== null ? browser.inserts.browserTitle : ""
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            id: manageButton
            objectName: "pluginManage"
            anchors { right: closeButton.left; top: parent.top; topMargin: Theme.space3; rightMargin: Theme.space2 }
            text: "Manage / Rescan\u2026"
            tip: "Block or unblock plug-ins, and rescan the plug-in folders for new ones"
            implicitHeight: 24
            visible: browser.manager !== null
            onClicked: {
                search.focus = false
                browser.manager.openManager()
            }
        }
        SButton {
            id: closeButton
            anchors { right: parent.right; top: parent.top; margins: Theme.space3 }
            text: "Close"
            implicitHeight: 24
            onClicked: browser.inserts.closeBrowser()
        }

        // Search.
        Rectangle {
            id: searchBox
            anchors { left: categories.right; right: parent.right; top: title.bottom
                      leftMargin: Theme.space3; rightMargin: Theme.space4; topMargin: Theme.space3 }
            height: 28
            radius: Theme.radius
            color: Theme.sunken
            border.color: search.activeFocus ? Theme.accent : Theme.borderSubtle
            TextInput {
                id: search
                objectName: "pluginSearch"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                color: Theme.text
                selectionColor: Theme.selectionFill
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                onActiveFocusChanged: browser.shell.setTextEntry(activeFocus)
                Keys.onEscapePressed: browser.inserts.closeBrowser()
                Keys.onUpPressed: browser.move(-1)
                Keys.onDownPressed: browser.move(1)
                Keys.onReturnPressed: browser.activate(browser.current)
                Keys.onEnterPressed: browser.activate(browser.current)
                Keys.onPressed: (event) => {
                    if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_D) {
                        browser.toggleCurrentFavourite()
                        event.accepted = true
                    }
                }
            }
            Text {
                anchors { fill: parent; leftMargin: Theme.space2 }
                verticalAlignment: Text.AlignVCenter
                visible: search.text.length === 0
                text: "Search by name, vendor, group or category"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }

        // Groups: only the ones with a result for this search.
        Column {
            id: categories
            anchors { left: parent.left; top: searchBox.top; leftMargin: Theme.space4 }
            width: 156
            spacing: 2
            Text {
                text: "GROUP"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
            }
            SButton {
                objectName: "pluginFavourites"
                width: categories.width
                implicitHeight: 24
                bold: false
                fontPx: Theme.textSmall
                alignLeft: true
                visible: browser.manager !== null
                text: "\u2605 Favourites (" + browser.favouriteCount + ")"
                tip: browser.favouritesOnly ? "Showing favourites only: click to show every plugin"
                                            : "Show only the plugins you starred"
                active: browser.favouritesOnly
                onClicked: {
                    browser.favouritesOnly = !browser.favouritesOnly
                    search.forceActiveFocus()
                }
            }
            Item { width: 1; height: Theme.space2; visible: browser.manager !== null }
            Repeater {
                model: [{ name: "", count: browser.baseEntries.length }].concat(browser.groupRows)
                SButton {
                    required property var modelData
                    width: categories.width
                    implicitHeight: 24
                    bold: false
                    fontPx: Theme.textSmall
                    alignLeft: true
                    text: (modelData.name.length === 0 ? "All plugins" : modelData.name) + " (" + modelData.count + ")"
                    tip: text
                    active: browser.category === modelData.name
                    onClicked: {
                        browser.category = modelData.name
                        search.forceActiveFocus()
                    }
                }
            }
        }

        // The list.
        ListView {
            id: list
            objectName: "pluginList"
            anchors { left: searchBox.left; right: searchBox.right; top: searchBox.bottom
                      bottom: messages.top; topMargin: Theme.space2; bottomMargin: Theme.space2 }
            clip: true
            spacing: 2
            model: browser.entries
            highlightMoveDuration: 0
            highlight: Rectangle {
                z: 2
                radius: Theme.radius
                color: "transparent"
                border.color: Theme.accent
                border.width: 2
            }
            section.property: "group"
            section.criteria: ViewSection.FullString
            section.delegate: Text {
                required property string section
                width: list.width
                height: 22
                verticalAlignment: Text.AlignBottom
                text: section.toUpperCase()
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
            }
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                readonly property bool fits: modelData.refusal.length === 0
                width: list.width
                height: fits ? 40 : 56
                radius: Theme.radius
                color: rowArea.containsMouse && fits ? Theme.hover : Theme.raised
                border.color: Theme.borderSubtle
                opacity: fits ? 1.0 : 0.6
                Text {
                    id: rowName
                    anchors { left: parent.left; top: parent.top; leftMargin: Theme.space2; topMargin: Theme.space1 }
                    text: row.modelData.name
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                }
                Text {
                    anchors { left: rowName.right; leftMargin: Theme.space2; baseline: rowName.baseline
                              right: favourite.left; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: row.modelData.format + " \u00b7 " + row.modelData.channels
                          + (row.modelData.widens ? " \u00b7 M>S" : "")
                          + (row.modelData.host.length > 0 ? " \u00b7 " + row.modelData.host : "")
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    anchors { left: parent.left; right: favourite.left; top: rowName.bottom
                              leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: row.modelData.vendor + (row.modelData.category.length > 0 ? "  \u00b7  " + row.modelData.category : "")
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    id: refusalText
                    visible: !row.fits
                    anchors { left: parent.left; right: favourite.left; bottom: parent.bottom
                              leftMargin: Theme.space2; rightMargin: Theme.space2; bottomMargin: Theme.space1 }
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: row.modelData.refusal
                    color: Theme.caution
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    Tip { text: row.modelData.refusal; shown: row.refusalHover && !row.fits }
                }
                property bool refusalHover: rowArea.containsMouse
                MouseArea {
                    id: rowArea
                    anchors.fill: parent
                    hoverEnabled: true
                    // A plugin that does not fit still answers, with why,
                    // in the held line below the list.
                    onClicked: {
                        list.currentIndex = row.index
                        browser.activate(row.modelData)
                        browser.focusSearch()
                    }
                }
                Item {
                    id: favourite
                    objectName: "pluginStar"
                    visible: browser.manager !== null
                    width: 24
                    height: 24
                    anchors { right: parent.right; rightMargin: Theme.space1; top: parent.top; topMargin: Theme.space1 }
                    readonly property bool on: browser.manager !== null
                                               && (browser.manager.favouritesRevision,
                                                   browser.manager.favouriteAt(row.modelData.index))
                    Text {
                        anchors.centerIn: parent
                        text: favourite.on ? "\u2605" : "\u2606"
                        color: favourite.on ? Theme.accent : Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            browser.manager.toggleFavouriteAt(row.modelData.index)
                            search.forceActiveFocus()
                        }
                    }
                }
            }
        }

        // Held lines between the list and the footer: why a row was refused,
        // and how many plugins the track's width hides.
        Column {
            id: messages
            anchors { left: searchBox.left; right: searchBox.right; bottom: footer.top
                      bottomMargin: Theme.space2 }
            spacing: Theme.space1
            Rectangle {
                id: noticeBar
                objectName: "pluginNotice"
                visible: browser.notice.length > 0
                width: parent.width
                height: 32
                radius: Theme.radius
                color: Theme.alarmSurface
                border.color: Theme.alarm
                Text {
                    anchors { left: parent.left; right: dismiss.left; verticalCenter: parent.verticalCenter
                              leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: browser.notice
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    Tip { text: browser.notice; shown: noticeHover.containsMouse }
                    MouseArea { id: noticeHover; anchors.fill: parent; hoverEnabled: true }
                }
                SButton {
                    id: dismiss
                    anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    text: "Dismiss"
                    implicitHeight: 22
                    onClicked: {
                        browser.notice = ""
                        search.forceActiveFocus()
                    }
                }
            }
            Rectangle {
                id: hiddenBar
                objectName: "pluginHidden"
                visible: browser.hiddenCount > 0
                width: parent.width
                height: 28
                radius: Theme.radius
                color: Theme.sunken
                border.color: Theme.borderSubtle
                Text {
                    anchors { left: parent.left; right: showRest.left; verticalCenter: parent.verticalCenter
                              leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: browser.hiddenCount + (browser.hiddenCount === 1 ? " plugin hidden: it does not"
                                                                           : " plugins hidden: they do not")
                          + " fit this track."
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                SButton {
                    id: showRest
                    objectName: "pluginShowHidden"
                    anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    text: "Show all formats"
                    implicitHeight: 22
                    onClicked: {
                        browser.inserts.showAllFormats = true
                        search.forceActiveFocus()
                    }
                }
            }
        }
        Row {
            id: footer
            anchors { left: searchBox.left; right: searchBox.right; bottom: parent.bottom; bottomMargin: Theme.space3 }
            spacing: Theme.space3
            SButton {
                id: showAll
                objectName: "pluginShowAll"
                implicitHeight: 24
                bold: false
                fontPx: Theme.textSmall
                text: "Show all formats"
                active: browser.inserts !== null && browser.inserts.showAllFormats
                onClicked: {
                    browser.inserts.showAllFormats = !browser.inserts.showAllFormats
                    search.forceActiveFocus()
                }
            }
            Text {
                objectName: "pluginEnterHint"
                anchors.verticalCenter: parent.verticalCenter
                width: footer.width - showAll.width - Theme.space3
                elide: Text.ElideRight
                text: browser.current === null ? "Up/Down choose, Esc closes."
                      : browser.current.refusal.length > 0
                        ? "Enter: " + browser.current.name + " does not fit this track (shows why)"
                        : "Enter inserts: " + browser.current.name + "   \u00b7   Ctrl+D stars"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
        Text {
            anchors.centerIn: list
            visible: browser.entries.length === 0
            width: list.width - 2 * Theme.space4
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: browser.inserts !== null && !browser.inserts.hasCatalog
                  ? "The engine has not sent its plugin catalog."
                  : browser.favouritesOnly && search.text.length === 0 && browser.category.length === 0
                    ? "No favourites yet: star a plugin to keep it here."
                  : search.text.length > 0 ? "No plugin matches \"" + search.text + "\"."
                  : browser.inserts !== null && !browser.inserts.showAllFormats && browser.hiddenCount > 0
                    ? "No plugin fits this track. Show all formats lists the rest."
                  : "The engine found no plugins. Open Manage / Rescan\u2026 and press Rescan."
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
    }

    PluginManager {
        objectName: "pluginManager"
        anchors.fill: parent
        z: 10
        visible: browser.manager !== null && browser.manager.open
        shell: browser.shell
        plugins: browser.manager
    }
}
