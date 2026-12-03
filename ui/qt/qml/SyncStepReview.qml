// SPDX-License-Identifier: GPL-3.0-or-later
//
// Step 3 of the Sync Tracks window: what Apply would do, read-only. The
// measured tempo and key, the drums' tempo windows, run-overs and kit
// figures (with Align drums on), and one row per track. The window shows
// this step only with a report made on the current setup and, for the
// drums, on the confirmed kit. When Apply would still be refused the
// reason is said here, above the table, and Apply stays grey. Draws what
// SyncTracksController says.
import QtQuick
import Sonora

Item {
    id: step
    required property var st
    required property bool running
    objectName: "stStepReview"
    // The drums panel's height: the window adds half of any height the
    // operator gave the sheet (all of it while the table is empty).
    property real drumsHeight: 196

    // Column widths of the table. Width beyond what the columns need is
    // shared between the reason (half) and the pieces, which take the rest.
    // The table keeps room on its right for the list's scroll bar.
    readonly property int barW: 12
    readonly property real statusExtra: Math.max(0, table.width - barW - 734 - 240) / 2
    readonly property var cols: [120, 300 + statusExtra, 50, 44, 70, 70, 80]
    readonly property real colsSum: 734 + statusExtra
    readonly property real piecesW: Math.max(60, table.width - barW - colsSum)

    // Tempo, key, totals.
    Column {
        id: summaryBox
        width: parent.width
        spacing: 2
        Repeater {
            model: [["stTempo", step.st.summary.tempo], ["stKey", step.st.summary.key], ["stTotals", step.st.summary.totals]]
            Text {
                required property var modelData
                objectName: modelData[0]
                visible: text.length > 0
                text: modelData[1] === undefined ? "" : modelData[1]
                color: modelData[0] === "stTotals" ? Theme.text : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }
        // Why Apply would be refused, in place of a button that lies.
        Text {
            objectName: "stApplyBlocker"
            width: parent.width
            visible: text.length > 0
            wrapMode: Text.WordWrap
            text: step.st.applyBlocker
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
    }

    // Phase 2: the tempo windows and the run-overs.
    SyncDrumsPanel {
        id: drumsPanel
        anchors { top: summaryBox.bottom; topMargin: Theme.space2; left: parent.left; right: parent.right }
        drums: step.st.drums
        panelHeight: step.drumsHeight
    }

    // One row per track.
    Item {
        id: table
        anchors { top: drumsPanel.bottom; topMargin: Theme.space2; bottom: notesText.top; bottomMargin: Theme.space1
                  left: parent.left; right: parent.right }
        clip: true
        Row {
            id: head
            height: 22
            visible: step.st.rows.length > 0
            Repeater {
                model: [["Track", step.cols[0]], ["Status and reason", step.cols[1]], ["Conf.", step.cols[2]], ["Cuts", step.cols[3]],
                        ["Median", step.cols[4]], ["Max", step.cols[5]], ["Worst join", step.cols[6]],
                        ["Offset of each piece", step.piecesW]]
                Text {
                    required property var modelData
                    width: modelData[1]
                    text: modelData[0]
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                }
            }
        }
        ListView {
            id: list
            objectName: "stRows"
            anchors { top: head.bottom; left: parent.left; right: parent.right; bottom: parent.bottom; rightMargin: step.barW }
            model: step.st.rows
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            delegate: Row {
                required property var modelData
                required property int index
                objectName: "stRow_" + index
                height: 24
                readonly property color ink: modelData.moves || modelData.status === "Reference" ? Theme.text : Theme.textSecondary
                Text { width: step.cols[0]; elide: Text.ElideRight; text: modelData.track; color: parent.ink
                       font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                Text { objectName: "stStatus_" + index; width: step.cols[1] - 8; elide: Text.ElideRight; text: modelData.status; color: parent.ink
                       font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                Text { width: step.cols[2]; text: modelData.confidence.toFixed(2); color: parent.ink
                       font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                Text { width: step.cols[3]; text: modelData.moves ? modelData.cuts : ""; color: parent.ink
                       font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                Text { width: step.cols[4]; text: modelData.moves ? modelData.medianMs.toFixed(1) + " ms" : ""; color: parent.ink
                       font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                Text { width: step.cols[5]; text: modelData.moves ? modelData.maxMs.toFixed(1) + " ms" : ""; color: parent.ink
                       font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                Text { width: step.cols[6]; text: modelData.moves ? modelData.worstJoinDb.toFixed(1) + " dB" : ""; color: parent.ink
                       font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                Text { width: step.piecesW; elide: Text.ElideRight; text: modelData.pieces.join("  "); color: parent.ink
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
            width: step.barW
        }
    }

    Text {
        id: notesText
        objectName: "stNotes"
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        height: text.length > 0 ? 18 : 0
        elide: Text.ElideRight
        text: step.st.notes.join("  ")
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
