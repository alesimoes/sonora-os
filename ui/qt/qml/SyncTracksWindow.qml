// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window (edit.sync_tracks, ADR-0353 Decision 6): pick what
// the tracks follow, Analyse, read one row per track (what happens to it and
// why), then Apply as one undo step. It draws what SyncTracksController says
// and keeps no state of its own beyond whether it is open and where the
// operator put and sized it (title bar and edges). While the analysis runs
// only Cancel works and the window does not close. A refusal is the held
// notice, not the status line. No press, drag or wheel turn over it reaches
// the Edit window underneath.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var st: controller
    readonly property bool running: st.busy
    objectName: "syncTracksWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    // Column widths of the table. Width beyond what the columns need is
    // shared between the reason (half) and the pieces, which take the rest.
    // The table keeps room on its right for the list's scroll bar.
    readonly property int barW: 12
    readonly property real statusExtra: Math.max(0, table.width - barW - 734 - 240) / 2
    readonly property var cols: [120, 300 + statusExtra, 50, 44, 70, 70, 80]
    readonly property real colsSum: 734 + statusExtra
    readonly property real piecesW: Math.max(60, table.width - barW - colsSum)

    // The sheet's rectangle. -1 = automatic (centred, sized to its content);
    // a drag on the title or an edge sets it, and it holds until the
    // interface restarts: the window item lives as long as the shell, so a
    // close and reopen keep it. Per viewer, never in the session file.
    property real userX: -1
    property real userY: -1
    property real userW: -1
    property real userH: -1
    readonly property real minW: 760
    readonly property real minH: 400
    // The drums panel's own height before the sheet is made taller.
    readonly property real drumsBase: 196
    readonly property real autoW: Math.min(width - 2 * Theme.space4, 1160)
    readonly property real autoH: Math.min(height - 2 * Theme.space4,
        (st.rows.length > 0 ? 620 : 330) + (st.drums.alignDrums ? drumsBase + 30 + Theme.space2 : 30))
    // Height the operator added over the automatic one: shared by the drums
    // panel and the track table (the panel takes all of it while the table
    // is empty).
    readonly property real extraH: Math.max(0, sheet.height - autoH)

    function clampTo(v, lo, hi) { return Math.max(lo, Math.min(hi, v)) }
    function placeSheet(x, y, w, h) {
        userW = w
        userH = h
        userX = x
        userY = y
    }

    function show() {
        st.open()
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (running) return
        visible = false
    }

    Keys.onEscapePressed: if (running) st.cancel(); else close()
    Keys.onReturnPressed: if (st.canAnalyse && st.state !== "preview") st.analyse()

    // Everything the pointer does over the window stays in it: every button,
    // the wheel and hover, whatever is underneath. Accepting the press is not
    // enough for the middle button: Qt still hands the press to pointer
    // handlers below, and the Edit window's middle-drag pan (a DragHandler
    // that may take over from anything) would steal the drag and move the
    // session. So the window keeps the press (preventStealing) and holds the
    // middle drag in a handler of its own that grants no takeover.
    component Sink: MouseArea {
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        preventStealing: true
        onWheel: (w) => w.accepted = true
        DragHandler {
            acceptedButtons: Qt.MiddleButton
            target: null
            dragThreshold: 0
            grabPermissions: PointerHandler.CanTakeOverFromAnything
        }
    }
    Sink { objectName: "stBackdrop"; anchors.fill: parent }

    Rectangle {
        id: sheet
        objectName: "stSheet"
        width: win.clampTo(win.userW < 0 ? win.autoW : win.userW, Math.min(win.minW, win.width), win.width)
        height: win.clampTo(win.userH < 0 ? win.autoH : win.userH, Math.min(win.minH, win.height), win.height)
        x: win.userX < 0 ? (win.width - width) / 2 : win.clampTo(win.userX, 0, Math.max(0, win.width - width))
        y: win.userY < 0 ? (win.height - height) / 2 : win.clampTo(win.userY, 0, Math.max(0, win.height - height))
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        Sink { anchors.fill: parent }

        SheetGrips {
            minWidth: win.minW
            minHeight: win.minH
            onResized: (x, y, w, h) => win.placeSheet(x, y, w, h)
        }

        Item {
            id: header
            x: Theme.space3
            width: parent.width - 2 * Theme.space3
            height: 36
            // The title bar moves the sheet; it stays inside the window.
            MouseArea {
                objectName: "stTitleBar"
                anchors.fill: parent
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                preventStealing: true
                property point from: Qt.point(0, 0)
                property point start: Qt.point(0, 0)
                onPressed: (m) => {
                    from = mapToItem(null, m.x, m.y)
                    start = Qt.point(sheet.x, sheet.y)
                }
                onPositionChanged: (m) => {
                    if (!pressed) return
                    const p = mapToItem(null, m.x, m.y)
                    // Only the place: a moved sheet keeps growing with its content.
                    win.userX = win.clampTo(start.x + p.x - from.x, 0, Math.max(0, win.width - sheet.width))
                    win.userY = win.clampTo(start.y + p.y - from.y, 0, Math.max(0, win.height - sheet.height))
                }
            }
            Text {
                objectName: "stTitle"
                anchors { left: parent.left; right: closeButton.left; verticalCenter: parent.verticalCenter }
                text: "Sync Tracks"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                id: closeButton
                objectName: "stClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 24
                text: "x"
                available: !win.running
                onClicked: if (available) win.close()
            }
        }

        // What the tracks follow, then Analyse / Cancel.
        Row {
            id: controls
            anchors { top: header.bottom; left: parent.left; leftMargin: Theme.space3 }
            spacing: Theme.space2
            height: 30
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Follow"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stRefAuto"
                text: "Automatic"
                active: win.st.reference === "auto"
                available: !win.running
                onClicked: if (available) win.st.setReference("auto")
            }
            SButton {
                objectName: "stRefGrid"
                text: "Session grid"
                active: win.st.reference === "grid"
                available: !win.running
                onClicked: if (available) win.st.setReference("grid")
            }
            SButton {
                objectName: "stRefTrack"
                text: win.st.reference === "track" && win.st.referenceTrack.length > 0
                      ? "Track: " + win.trackName(win.st.referenceTrack) : "A track..."
                active: win.st.reference === "track"
                available: !win.running
                onClicked: if (available) trackPick.visible = !trackPick.visible
            }
            SButton {
                objectName: "stAnalyse"
                text: "Analyse"
                available: win.st.canAnalyse
                onClicked: if (available) win.st.analyse()
            }
            SButton {
                objectName: "stCancel"
                text: "Cancel"
                available: win.st.state === "analysing"
                onClicked: if (available) win.st.cancel()
            }
            Text {
                objectName: "stProgress"
                anchors.verticalCenter: parent.verticalCenter
                visible: win.st.state === "analysing"
                text: win.st.progressText
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }
        Column {
            id: trackPick
            objectName: "stTrackPick"
            visible: false
            z: 5
            x: Theme.space3 + 260
            anchors.top: controls.bottom
            Repeater {
                model: win.st.audioTracks
                SButton {
                    required property var modelData
                    objectName: "stPick_" + modelData.id
                    width: 200
                    text: modelData.name
                    onClicked: { win.st.setReferenceTrack(modelData.id); trackPick.visible = false }
                }
            }
        }

        // How hard it corrects: a preset, its meaning in one line, and the
        // two numbers behind it under Advanced (editing them reads Custom).
        Row {
            id: feelRow
            objectName: "stFeelRow"
            anchors { top: controls.bottom; topMargin: Theme.space1; left: parent.left; leftMargin: Theme.space3 }
            spacing: Theme.space2
            height: 30
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: 46
                text: "Preset"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            Repeater {
                model: [{ key: "tight", label: "Tight" }, { key: "natural", label: "Natural" }, { key: "loose", label: "Loose" }]
                SButton {
                    required property var modelData
                    objectName: "stPreset_" + modelData.key
                    text: modelData.label
                    active: win.st.preset === modelData.key
                    available: !win.running
                    onClicked: if (available) win.st.setPreset(modelData.key)
                }
            }
            SButton {
                objectName: "stAdvanced"
                text: advRow.visible ? "Advanced \u25BE" : "Advanced \u25B8"
                onClicked: advRow.visible = !advRow.visible
            }
            Text {
                objectName: "stPresetCaption"
                anchors.verticalCenter: parent.verticalCenter
                text: win.st.presetCaption
                color: win.st.preset === "custom" ? Theme.text : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
        SyncTracksAdvancedRow {
            id: advRow
            anchors { top: feelRow.bottom; topMargin: Theme.space1; left: parent.left; leftMargin: Theme.space3 + 46 + Theme.space2 }
            st: win.st
            running: win.running
        }

        // Phase 2: Align drums and its preset (off by default).
        SyncDrumsRow {
            id: drumsRow
            anchors { top: advRow.visible ? advRow.bottom : feelRow.bottom; topMargin: Theme.space1; left: parent.left; leftMargin: Theme.space3 }
            drums: win.st.drums
            running: win.running
        }

        // The scan can take minutes: a bar on the runner's own step count,
        // sliding (indeterminate) until its first line.
        Rectangle {
            id: bar
            objectName: "stProgressBar"
            readonly property bool indeterminate: win.st.progressSteps <= 0
            readonly property real fraction: indeterminate ? 0 : Math.min(1, win.st.progressStep / win.st.progressSteps)
            visible: win.st.state === "analysing"
            anchors { top: drumsRow.bottom; topMargin: 4; left: parent.left; right: parent.right
                      leftMargin: Theme.space3; rightMargin: Theme.space3 }
            height: 6
            radius: 3
            color: Theme.sunken
            clip: true
            Rectangle {
                id: fill
                height: parent.height
                radius: 3
                color: Theme.accent
                width: bar.indeterminate ? parent.width * 0.2 : parent.width * bar.fraction
                SequentialAnimation on x {
                    running: bar.visible && bar.indeterminate
                    loops: Animation.Infinite
                    NumberAnimation { from: 0; to: bar.width * 0.8; duration: 900 }
                    NumberAnimation { from: bar.width * 0.8; to: 0; duration: 900 }
                }
            }
        }

        // The held notice: a refusal stays until dismissed.
        Rectangle {
            id: noticeBox
            objectName: "stNotice"
            visible: win.st.notice.length > 0
            anchors { top: bar.bottom; topMargin: Theme.space2; left: parent.left; right: parent.right
                      leftMargin: Theme.space3; rightMargin: Theme.space3 }
            height: visible ? 34 : 0
            radius: Theme.radius
            color: Theme.raised
            border.color: win.st.state === "failed" ? Theme.caution : Theme.borderSubtle
            Text {
                objectName: "stNoticeText"
                anchors { left: parent.left; right: dismiss.left; verticalCenter: parent.verticalCenter; margins: Theme.space2 }
                text: win.st.notice
                elide: Text.ElideRight
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                id: dismiss
                objectName: "stDismiss"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
                width: 60
                text: "OK"
                onClicked: win.st.dismissNotice()
            }
        }

        // Tempo, key, totals.
        Column {
            id: summaryBox
            anchors { top: noticeBox.bottom; topMargin: Theme.space2; left: parent.left; leftMargin: Theme.space3 }
            visible: win.st.rows.length > 0
            spacing: 2
            Repeater {
                model: [["stTempo", win.st.summary.tempo], ["stKey", win.st.summary.key], ["stTotals", win.st.summary.totals]]
                Text {
                    required property var modelData
                    objectName: modelData[0]
                    visible: text.length > 0
                    text: modelData[1] === undefined ? "" : modelData[1]
                    color: modelData[0] === "stTotals" ? Theme.text : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
            }
        }

        // Phase 2: the kit list, the tempo windows and the run-overs.
        SyncDrumsPanel {
            id: drumsPanel
            anchors { top: summaryBox.bottom; topMargin: Theme.space2; left: parent.left; right: parent.right
                      leftMargin: Theme.space3; rightMargin: Theme.space3 }
            drums: win.st.drums
            running: win.running
            panelHeight: win.drumsBase + (win.st.rows.length > 0 ? win.extraH / 2 : win.extraH)
        }

        // One row per track.
        Item {
            id: table
            anchors { top: drumsPanel.bottom; topMargin: Theme.space2; bottom: footer.top; bottomMargin: Theme.space2
                      left: parent.left; right: parent.right; leftMargin: Theme.space3; rightMargin: Theme.space3 }
            clip: true
            Row {
                id: head
                height: 22
                visible: win.st.rows.length > 0
                Repeater {
                    model: [["Track", win.cols[0]], ["Status and reason", win.cols[1]], ["Conf.", win.cols[2]], ["Cuts", win.cols[3]],
                            ["Median", win.cols[4]], ["Max", win.cols[5]], ["Worst join", win.cols[6]],
                            ["Offset of each piece", win.piecesW]]
                    Text {
                        required property var modelData
                        width: modelData[1]
                        text: modelData[0]
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                    }
                }
            }
            Text {
                objectName: "stHint"
                visible: win.st.rows.length === 0 && (win.st.state === "idle" || win.st.state === "analysing")
                anchors { top: parent.top; topMargin: Theme.space3; left: parent.left; right: parent.right }
                wrapMode: Text.WordWrap
                text: win.running
                      ? "Listening to every audio track. Nothing in the session changes while this runs; Cancel stops it."
                      : "Analyse listens to every audio track, finds the tempo and where each one drifts from the "
                        + "reference, and lists what it would do. Nothing changes until you press Apply, and Apply is "
                        + "one undo step."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            ListView {
                id: list
                objectName: "stRows"
                anchors { top: head.bottom; left: parent.left; right: parent.right; bottom: parent.bottom; rightMargin: win.barW }
                model: win.st.rows
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                delegate: Row {
                    required property var modelData
                    required property int index
                    objectName: "stRow_" + index
                    height: 24
                    readonly property color ink: modelData.moves || modelData.status === "Reference" ? Theme.text : Theme.textSecondary
                    Text { width: win.cols[0]; elide: Text.ElideRight; text: modelData.track; color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                    Text { objectName: "stStatus_" + index; width: win.cols[1] - 8; elide: Text.ElideRight; text: modelData.status; color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                    Text { width: win.cols[2]; text: modelData.confidence.toFixed(2); color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                    Text { width: win.cols[3]; text: modelData.moves ? modelData.cuts : ""; color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                    Text { width: win.cols[4]; text: modelData.moves ? modelData.medianMs.toFixed(1) + " ms" : ""; color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                    Text { width: win.cols[5]; text: modelData.moves ? modelData.maxMs.toFixed(1) + " ms" : ""; color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                    Text { width: win.cols[6]; text: modelData.moves ? modelData.worstJoinDb.toFixed(1) + " dB" : ""; color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                    Text { width: win.piecesW; elide: Text.ElideRight; text: modelData.pieces.join("  "); color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textSmall } }
                }
            }
            // Above the rows, so a press on it scrolls and never reaches one.
            StripScrollBar {
                flick: list
                vertical: true
                thumbName: "stRowsBar"
                z: 2
                anchors { right: parent.right; top: list.top; bottom: list.bottom }
                width: win.barW
            }
        }

        Row {
            id: footer
            anchors { bottom: parent.bottom; bottomMargin: Theme.space3; left: parent.left; leftMargin: Theme.space3 }
            spacing: Theme.space2
            height: 30
            SButton {
                objectName: "stApply"
                text: "Apply"
                available: win.st.canApply
                onClicked: if (available) win.st.apply()
            }
            SButton {
                objectName: "stSetTempo"
                text: "Set session tempo"
                available: win.st.canSetTempo
                onClicked: if (available) win.st.setSessionTempo()
            }
            Text {
                objectName: "stNotes"
                anchors.verticalCenter: parent.verticalCenter
                text: win.st.notes.join("  ")
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }

    function trackName(id) {
        const t = st.audioTracks
        for (let i = 0; i < t.length; ++i) if (t[i].id === id) return t[i].name
        return id
    }
}
