// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window (edit.sync_tracks, ADR-0353 Decision 6): pick what
// the tracks follow, Analyse, read one row per track (what happens to it and
// why), then Apply as one undo step. It draws what SyncTracksController says
// and keeps no state of its own beyond whether it is open. While the
// analysis runs only Cancel works and the window does not close. A refusal
// is the held notice, not the status line.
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

    // Column widths of the table; the last column (the pieces) takes the rest.
    readonly property var cols: [120, 300, 50, 44, 70, 70, 80]
    readonly property int colsSum: 734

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

    MouseArea { anchors.fill: parent }

    Rectangle {
        id: sheet
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 1040)
        height: Math.min(parent.height - 2 * Theme.space4,
                         (st.rows.length > 0 ? 620 : 330) + (st.drums.alignDrums ? drumsPanel.height + 30 + Theme.space2 : 30))
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Item {
            id: header
            x: Theme.space3
            width: parent.width - 2 * Theme.space3
            height: 36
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
        Row {
            id: advRow
            objectName: "stAdvancedRow"
            visible: false
            anchors { top: feelRow.bottom; topMargin: Theme.space1; left: parent.left; leftMargin: Theme.space3 + 46 + Theme.space2 }
            spacing: Theme.space2
            height: visible ? 30 : 0
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Tolerance"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stTolDown"
                text: "\u2212"
                available: !win.running && win.st.toleranceMs > 0
                onClicked: if (available) win.st.setToleranceMs(win.st.toleranceMs - 0.5)
            }
            Text {
                objectName: "stTolValue"
                anchors.verticalCenter: parent.verticalCenter
                width: 56
                horizontalAlignment: Text.AlignHCenter
                text: win.st.toleranceMs.toFixed(1) + " ms"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stTolUp"
                text: "+"
                available: !win.running && win.st.toleranceMs < 30
                onClicked: if (available) win.st.setToleranceMs(win.st.toleranceMs + 0.5)
            }
            Item { width: Theme.space3; height: 1 }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Strength"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stStrDown"
                text: "\u2212"
                available: !win.running && win.st.strengthPercent > 0
                onClicked: if (available) win.st.setStrengthPercent(win.st.strengthPercent - 5)
            }
            Text {
                objectName: "stStrValue"
                anchors.verticalCenter: parent.verticalCenter
                width: 48
                horizontalAlignment: Text.AlignHCenter
                text: win.st.strengthPercent + " %"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stStrUp"
                text: "+"
                available: !win.running && win.st.strengthPercent < 100
                onClicked: if (available) win.st.setStrengthPercent(win.st.strengthPercent + 5)
            }
            Item { width: Theme.space3; height: 1 }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Scan"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stScanDown"
                text: "\u2212"
                available: !win.running && win.st.scanMs > 20
                onClicked: if (available) win.st.setScanMs(Math.max(20, win.st.scanMs - 5))
            }
            Text {
                objectName: "stScanValue"
                anchors.verticalCenter: parent.verticalCenter
                width: 56
                horizontalAlignment: Text.AlignHCenter
                text: win.st.scanMs + " ms"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stScanUp"
                text: "+"
                available: !win.running && win.st.scanMs < 150
                onClicked: if (available) win.st.setScanMs(Math.min(150, win.st.scanMs + 5))
            }
            Item { width: Theme.space3; height: 1 }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Max offset"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stMaxLagDown"
                text: "\u2212"
                available: !win.running && win.st.maxLagMs > 20
                onClicked: if (available) win.st.setMaxLagMs(Math.max(20, win.st.maxLagMs - 10))
            }
            Text {
                objectName: "stMaxLagValue"
                anchors.verticalCenter: parent.verticalCenter
                width: 56
                horizontalAlignment: Text.AlignHCenter
                text: win.st.maxLagMs + " ms"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
            SButton {
                objectName: "stMaxLagUp"
                text: "+"
                available: !win.running && win.st.maxLagMs < 120
                onClicked: if (available) win.st.setMaxLagMs(Math.min(120, win.st.maxLagMs + 10))
            }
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
                            ["Offset of each piece", Math.max(60, table.width - win.colsSum)]]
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
                anchors { top: head.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
                model: win.st.rows
                clip: true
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
                    Text { width: Math.max(60, table.width - win.colsSum); elide: Text.ElideRight; text: modelData.pieces.join("  "); color: parent.ink
                           font { family: Theme.fontFamily; pixelSize: Theme.textSmall } }
                }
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
