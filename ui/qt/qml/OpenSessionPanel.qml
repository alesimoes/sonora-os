// SPDX-License-Identifier: GPL-3.0-or-later
//
// The start / Open dashboard. Actions on the left (New Session, New from
// Template, Import Session), the saved sessions on the right, newest first,
// each with its name, folder, date, sample rate, track count and, when audio
// it names is gone, how many files. Sessions opened from other folders are in
// it too. Type to filter, Up and Down to move, Return or a double click to
// open, Ctrl+Delete (or the x on a row) to remove a row from the list.
// Removing hides the row; the session's folder is never touched. Versions
// shows what the chosen session can go back to; Browse opens a session from
// any folder, except on the appliance, where an operator must never reach a
// file browser.
import QtQuick
import QtQuick.Dialogs
import Sonora

Item {
    id: panel
    required property ShellModel shell
    required property SessionModel session
    objectName: "openPanel"
    visible: false
    anchors.fill: parent
    z: 10

    property var entries: []
    property var recordings: []
    property var rows: []
    property bool discard: false
    property bool byName: false
    // The session whose versions are listed instead of the sessions, or null.
    property var versionsOf: null
    property var versions: []
    // A refusal the operator must see is held here, not on the status line.
    property string problem
    readonly property alias search: searchInput
    readonly property alias list: sessionList

    signal newRequested()
    signal templateRequested()
    signal importRequested()

    function show() {
        entries = session.sessionList()
        recordings = session.unsavedRecordingList()
        discard = false
        problem = ""
        versionsOf = null
        searchInput.text = ""
        rebuild()
        visible = true
        searchInput.forceActiveFocus()
    }
    // Shown at `file`, which may be in no list, for the operator to decide.
    function present(file) {
        show()
        choose(file)
        problem = refusal(session.sessionRow(file).name)
    }
    function choose(file) {
        let i = rows.findIndex(r => r.file === file)
        if (i < 0) {
            entries = [session.sessionRow(file)].concat(entries)
            rebuild()
            i = rows.findIndex(r => r.file === file)
        }
        sessionList.currentIndex = i
    }
    function refusal(name) {
        return session.dirty && !discard
             ? name + " was not opened: the session you have open has unsaved edits. Save it, or choose Discard edits and press Open."
             : name + " was not opened"
    }
    function browsed(url) {
        const file = session.sessionFileOfUrl(url)
        if (session.openSession(file, discard)) { close(); return }
        const said = refusal(file)
        versionsOf = null
        searchInput.text = ""
        choose(file)
        problem = said
    }
    function showVersions() {
        const i = sessionList.currentIndex
        if (i < 0 || versionsOf !== null) return
        const of = rows[i]
        versions = session.sessionVersions(of.file)
        searchInput.text = ""
        versionsOf = of
        problem = ""
        rebuild()
    }
    function leaveVersions() {
        const file = versionsOf.file
        versionsOf = null
        searchInput.text = ""
        problem = ""
        rebuild()
        sessionList.currentIndex = Math.max(0, rows.findIndex(r => r.file === file))
    }
    function close() {
        visible = false
        searchInput.focus = false
        shell.setTextEntry(false)
    }
    function rebuild() {
        const q = searchInput.text.trim().toLowerCase()
        const from = versionsOf !== null ? versions : entries
        const kept = from.filter(e => q.length === 0 || e.name.toLowerCase().indexOf(q) >= 0
                                         || e.folder.toLowerCase().indexOf(q) >= 0)
        // The versions come in their order: as saved, the autosave, the rest.
        if (versionsOf === null) {
            kept.sort((a, b) => byName ? a.name.localeCompare(b.name) : b.modified - a.modified)
        }
        rows = kept
        sessionList.currentIndex = kept.length > 0 ? 0 : -1
    }
    function openRow(r) {
        const opened = r.version ? session.openVersion(r.file, r.restore, discard)
                                 : session.openSession(r.file, discard)
        if (opened) close()
        else problem = refusal(r.name)
    }
    function openCurrent() {
        if (sessionList.currentIndex >= 0) openRow(rows[sessionList.currentIndex])
    }
    function removeCurrent() {
        const i = sessionList.currentIndex
        if (i < 0 || versionsOf !== null) return
        if (!session.removeFromSessionList(rows[i].file)) {
            problem = "Could not remove " + rows[i].name + " from the list"
            return
        }
        entries = session.sessionList()
        rebuild()
        sessionList.currentIndex = Math.min(i, rows.length - 1)
    }
    function move(by) {
        if (rows.length === 0) return
        sessionList.currentIndex = Math.max(0, Math.min(rows.length - 1, sessionList.currentIndex + by))
    }
    function rateText(r) { return r > 0 ? (r / 1000) + " kHz" : "" }

    FileDialog {
        id: browseDialog
        objectName: "openBrowseDialog"
        title: "Open Session"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Sonora sessions (*.sonora)"]
        onAccepted: panel.browsed(selectedFile)
    }

    MouseArea {
        anchors.fill: parent
        onClicked: panel.close()
    }

    Rectangle {
        id: card
        objectName: "openCard"
        anchors.centerIn: parent
        width: Math.min(panel.width - 2 * Theme.space6, 900)
        height: Math.min(panel.height - 2 * Theme.space6, 600)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }  // a click inside does not close it

        // --- Left: what to do ---------------------------------------------------
        Rectangle {
            id: side
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: 210
            radius: Theme.radius
            color: Theme.window
            Rectangle {  // squares the corners that meet the list
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                width: Theme.radius
                color: parent.color
            }
            Column {
                anchors { fill: parent; margins: Theme.space4 }
                spacing: Theme.space2
                Text {
                    text: "Sessions"
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: panel.session.sessionsFolder()
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
                Item { width: 1; height: Theme.space2 }
                SButton {
                    objectName: "openNew"
                    width: parent.width
                    implicitHeight: 32
                    text: "New Session…"
                    alignLeft: true
                    bold: true
                    fontPx: Theme.textBody
                    active: true
                    onClicked: { panel.close(); panel.newRequested() }
                }
                SButton {
                    objectName: "openNewFromTemplate"
                    width: parent.width
                    implicitHeight: 32
                    text: "New from Template…"
                    alignLeft: true
                    bold: false
                    fontPx: Theme.textBody
                    onClicked: { panel.close(); panel.templateRequested() }
                }
                SButton {
                    objectName: "openBrowse"
                    width: parent.width
                    implicitHeight: 32
                    visible: panel.session.browseAllowed()
                    text: "Browse…"
                    alignLeft: true
                    bold: false
                    fontPx: Theme.textBody
                    onClicked: browseDialog.open()
                }
                SButton {
                    objectName: "openImport"
                    width: parent.width
                    implicitHeight: 32
                    text: "Import Session…"
                    alignLeft: true
                    bold: false
                    fontPx: Theme.textBody
                    onClicked: { panel.close(); panel.importRequested() }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: "Import reads an AAF, OMF, Pro Tools (.ptx) or MIDI file as a new session."
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
        }

        // --- Right: the sessions ------------------------------------------------
        Item {
            id: main
            readonly property real nameWidth: width - 340 - 24 - 2 * Theme.space2
            anchors { left: side.right; right: parent.right; top: parent.top; bottom: parent.bottom; margins: Theme.space4 }

            Rectangle {
                id: searchBox
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 30
                radius: Theme.radiusSmall
                color: Theme.window
                border.color: searchInput.activeFocus ? Theme.accent : Theme.borderStrong
                TextInput {
                    id: searchInput
                    objectName: "openSearch"
                    anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: Theme.text
                    selectionColor: Theme.selectionFill
                    selectedTextColor: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    onActiveFocusChanged: panel.shell.setTextEntry(activeFocus)
                    onTextChanged: { panel.problem = ""; panel.rebuild() }
                    Keys.onEscapePressed: panel.versionsOf !== null ? panel.leaveVersions() : panel.close()
                    Keys.onReturnPressed: panel.openCurrent()
                    Keys.onEnterPressed: panel.openCurrent()
                    Keys.onDownPressed: panel.move(1)
                    Keys.onUpPressed: panel.move(-1)
                    Keys.onPressed: (e) => {
                        if (e.key === Qt.Key_PageDown) { panel.move(8); e.accepted = true }
                        else if (e.key === Qt.Key_PageUp) { panel.move(-8); e.accepted = true }
                        else if (e.key === Qt.Key_Delete && (e.modifiers & Qt.ControlModifier)) {
                            panel.removeCurrent(); e.accepted = true
                        }
                    }
                }
                Text {
                    anchors { fill: parent; leftMargin: Theme.space2 }
                    verticalAlignment: Text.AlignVCenter
                    visible: searchInput.text.length === 0
                    text: panel.versionsOf !== null ? "Versions of " + panel.versionsOf.name
                                                    : "Search sessions by name or folder"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
            }

            // Column heads: a click on Name or Modified orders the list by it.
            Row {
                id: heads
                anchors { left: parent.left; right: parent.right; top: searchBox.bottom; topMargin: Theme.space2 }
                height: 20
                leftPadding: Theme.space2
                component Head: Text {
                    color: Theme.textSecondary
                    verticalAlignment: Text.AlignVCenter
                    height: parent.height
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold; capitalization: Font.AllUppercase }
                }
                Head {
                    objectName: "openSortName"
                    width: main.nameWidth
                    text: "Name" + (panel.byName ? "  ▾" : "")
                    color: panel.byName ? Theme.text : Theme.textSecondary
                    MouseArea { anchors.fill: parent; onClicked: { panel.byName = true; panel.rebuild() } }
                }
                Head {
                    objectName: "openSortDate"
                    width: 120
                    text: "Modified" + (!panel.byName ? "  ▾" : "")
                    color: !panel.byName ? Theme.text : Theme.textSecondary
                    MouseArea { anchors.fill: parent; onClicked: { panel.byName = false; panel.rebuild() } }
                }
                Head { width: 70; text: "Rate" }
                Head { width: 56; text: "Tracks" }
                Head { width: 94; text: "Audio" }
            }
            Rectangle {
                anchors { left: parent.left; right: parent.right; top: heads.bottom }
                height: 1
                color: Theme.borderSubtle
            }

            ListView {
                id: sessionList
                objectName: "openList"
                anchors { left: parent.left; right: parent.right; top: heads.bottom; topMargin: Theme.space1; bottom: footer.top; bottomMargin: Theme.space2 }
                clip: true
                model: panel.rows
                currentIndex: -1
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 0

                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool unreadable: modelData.problem.length > 0
                    objectName: "openRow"
                    width: sessionList.width
                    height: 44
                    radius: Theme.radiusSmall
                    color: index === sessionList.currentIndex ? Theme.raised
                           : rowArea.containsMouse ? Theme.hover : "transparent"
                    border.color: index === sessionList.currentIndex ? Theme.accent : "transparent"

                    MouseArea {
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { sessionList.currentIndex = row.index; searchInput.forceActiveFocus() }
                        onDoubleClicked: panel.openRow(row.modelData)
                    }
                    Column {
                        anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                        width: main.nameWidth - Theme.space2
                        spacing: 2
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: row.modelData.name
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideMiddle
                            text: row.unreadable ? row.modelData.problem : row.modelData.folder
                            color: row.unreadable ? Theme.alarm : Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                        }
                    }
                    Row {
                        anchors { right: parent.right; rightMargin: Theme.space2 + 24; verticalCenter: parent.verticalCenter }
                        spacing: 0
                        component Cell: Text {
                            height: 44
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            color: Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                        Cell { width: 120; text: row.modelData.date }
                        Cell { width: 70; text: panel.rateText(row.modelData.rate) }
                        Cell { width: 56; text: row.modelData.tracks >= 0 ? row.modelData.tracks : "" }
                        Item {
                            width: 94; height: 44
                            Rectangle {
                                objectName: "openStatus"
                                anchors.verticalCenter: parent.verticalCenter
                                visible: row.modelData.current || row.modelData.missing > 0 || row.unreadable
                                width: chip.implicitWidth + 2 * Theme.space2
                                height: 18
                                radius: 9
                                color: row.unreadable ? Theme.alarmSurface
                                       : row.modelData.missing > 0 ? Theme.sunken : Theme.accent
                                border.color: row.unreadable ? Theme.alarm
                                              : row.modelData.missing > 0 ? Theme.caution : "transparent"
                                Text {
                                    id: chip
                                    anchors.centerIn: parent
                                    text: row.unreadable ? "Unreadable"
                                          : row.modelData.missing > 0 ? row.modelData.missing + " missing"
                                          : "Open now"
                                    color: row.unreadable ? Theme.alarm
                                           : row.modelData.missing > 0 ? Theme.caution : Theme.textOnAccent
                                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                                }
                            }
                        }
                    }
                    SButton {
                        objectName: "openRemove"
                        anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                        implicitWidth: 22
                        implicitHeight: 22
                        visible: !row.modelData.version
                                 && (rowArea.containsMouse || row.index === sessionList.currentIndex)
                        text: "×"
                        bold: false
                        fontPx: Theme.textBody
                        onClicked: { sessionList.currentIndex = row.index; panel.removeCurrent() }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: panel.rows.length === 0
                    horizontalAlignment: Text.AlignHCenter
                    text: panel.versionsOf === null && panel.entries.length === 0 ? "No saved sessions yet.\nNew Session makes one; Save puts it here."
                                                     : "No session matches “" + searchInput.text + "”."
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
            }

            Column {
                id: footer
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                spacing: Theme.space2

                // ADR-0018 section 3: takes the engine was recording into a
                // session never saved; opening one offers them for placing.
                Column {
                    visible: panel.recordings.length > 0
                    width: parent.width
                    spacing: Theme.space1
                    Text {
                        text: "Unsaved recordings"
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: "Never saved. Open one to get its last autosave back, or to place its takes when it has none; then save to name it."
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                    }
                    Flow {
                        width: parent.width
                        spacing: Theme.space1
                        Repeater {
                            model: panel.recordings
                            SButton {
                                required property var modelData
                                objectName: "unsavedRecording"
                                implicitHeight: 24
                                bold: false
                                fontPx: Theme.textSmall
                                text: modelData.name + (modelData.current ? "  (open now)"
                                                       : modelData.autosave.length > 0 ? "  autosaved " + modelData.date : "")
                                onClicked: {
                                    if (panel.session.openRecording(modelData.folder, panel.discard)) panel.close()
                                    else panel.problem = modelData.name + " was not opened"
                                }
                            }
                        }
                    }
                }
                Text {
                    objectName: "openProblem"
                    visible: panel.problem.length > 0
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: panel.problem
                    color: Theme.alarm
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                }
                // Unsaved edits are lost only when the operator says so.
                Row {
                    visible: panel.session.dirty
                    spacing: Theme.space2
                    SButton {
                        objectName: "openDiscard"
                        text: "Discard edits"
                        implicitHeight: 24
                        active: panel.discard
                        activeColour: Theme.caution
                        onClicked: panel.discard = !panel.discard
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "This session has unsaved edits."
                        color: Theme.caution
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
                Item {
                    width: parent.width
                    height: 28
                    Text {
                        anchors { left: parent.left; right: footButtons.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                        elide: Text.ElideRight
                        text: panel.versionsOf !== null ? "A backup opens as it was; Save As keeps it under a new name"
                              : "Return or double click opens    Ctrl+Delete removes from list"
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                    }
                    Row {
                        id: footButtons
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: Theme.space2
                        SButton {
                            objectName: "openVersions"
                            text: panel.versionsOf !== null ? "Back to sessions" : "Versions…"
                            implicitHeight: 26
                            available: panel.versionsOf !== null || panel.rows.length > 0
                            onClicked: panel.versionsOf !== null ? panel.leaveVersions() : panel.showVersions()
                        }
                        SButton {
                            objectName: "openCancel"
                            text: "Cancel"
                            implicitHeight: 26
                            onClicked: panel.close()
                        }
                        SButton {
                            objectName: "openConfirm"
                            text: "Open"
                            implicitHeight: 26
                            implicitWidth: 72
                            active: panel.rows.length > 0
                            available: panel.rows.length > 0
                            onClicked: panel.openCurrent()
                        }
                    }
                }
            }
        }
    }
}
