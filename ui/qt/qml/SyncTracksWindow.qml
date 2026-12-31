// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window (edit.sync_tracks, ADR-0353 Decision 6) as steps:
// 1 Setup (what to follow, the feel, Align drums, the tempo map; Analyse),
// 2 Drums (the kit to confirm; Confirm and analyse), 3 Review (what Apply
// would do; Apply), 4 Done. The strip on top says where the operator is,
// one primary button per step sits at the bottom right, Back goes one step
// back. The steps are SyncWizard's (C++); a step's content is shown only
// when what it reads is current. The window keeps no state of its own
// beyond whether it is open and where the operator put and sized it
// (title bar and edges). While the analysis runs only Cancel works and the
// window does not close. A refusal is the held notice, not the status
// line. No press, drag or wheel turn over it reaches the Edit window.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var st: controller
    readonly property var wiz: controller.wizard
    readonly property bool running: st.busy
    objectName: "syncTracksWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    // The sheet's rectangle. -1 = automatic (centred, sized to the step);
    // a drag on the title or an edge sets it, and it holds until the
    // interface restarts: the window item lives as long as the shell, so a
    // close and reopen keep it. Per viewer, never in the session file.
    property real userX: -1
    property real userY: -1
    property real userW: -1
    property real userH: -1
    readonly property real minW: 760
    readonly property real minH: 400
    // The Review step's drums panel before the sheet is made taller.
    readonly property real drumsBase: 196
    readonly property real autoW: Math.min(width - 2 * Theme.space4, 1160)
    readonly property real stepH: wiz.step === "setup" ? 430
        : wiz.step === "drums" ? 470
        : wiz.step === "review" ? (st.rows.length > 0 ? 580 : 380) + (st.drums.alignDrums ? drumsBase + Theme.space2 : 0)
        : 400
    readonly property real autoH: Math.min(height - 2 * Theme.space4, stepH)
    // Height the operator added over the automatic one: the Review step
    // shares it between the drums panel and the track table.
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
    // Return is the step's primary, except Apply: that one is pressed.
    function primary() {
        if (running) return
        if (wiz.step === "setup" && st.canAnalyse) st.analyse()
        else if (wiz.step === "drums") wiz.confirmAndAnalyse()
        else if (wiz.step === "done") close()
    }

    Keys.onEscapePressed: if (running) st.cancel(); else close()
    Keys.onReturnPressed: primary()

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
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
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

        // Where the operator is: 1 Setup > 2 Drums > 3 Review > 4 Done.
        // Drums reads "skipped" while Align drums is off.
        Row {
            id: strip
            objectName: "stSteps"
            anchors { top: header.bottom; left: parent.left; leftMargin: Theme.space3 }
            height: 24
            spacing: Theme.space2
            Repeater {
                model: [{ key: "setup", label: "1 Setup" }, { key: "drums", label: "2 Drums" },
                        { key: "review", label: "3 Review" }, { key: "done", label: "4 Done" }]
                Row {
                    id: cell
                    required property var modelData
                    required property int index
                    spacing: Theme.space2
                    readonly property bool current: win.wiz.stepIndex === index
                    readonly property bool skipped: modelData.key === "drums" && !win.wiz.drumsStep
                    Text {
                        visible: cell.index > 0
                        anchors.verticalCenter: parent.verticalCenter
                        text: "›"
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    Rectangle {
                        objectName: "stStep_" + cell.modelData.key
                        readonly property bool current: cell.current
                        width: stepLabel.implicitWidth + 2 * Theme.space2
                        height: 22
                        radius: Theme.radiusSmall
                        color: cell.current ? Theme.accent : "transparent"
                        Text {
                            id: stepLabel
                            anchors.centerIn: parent
                            text: cell.modelData.label + (cell.skipped ? " (skipped)" : "")
                            color: cell.current ? Theme.textOnAccent
                                  : cell.skipped || win.wiz.stepIndex < cell.index ? Theme.textTertiary
                                  : Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textBody
                                   weight: cell.current ? Font.DemiBold : Font.Normal }
                        }
                    }
                }
            }
        }

        // The scan can take minutes: a bar on the runner's own step count,
        // sliding (indeterminate) until its first line.
        Rectangle {
            id: bar
            objectName: "stProgressBar"
            readonly property bool indeterminate: win.st.progressSteps <= 0
            readonly property real fraction: indeterminate ? 0 : Math.min(1, win.st.progressStep / win.st.progressSteps)
            visible: win.st.state === "analysing"
            anchors { top: strip.bottom; topMargin: 4; left: parent.left; right: parent.right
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

        // The held notice: a refusal stays until dismissed. Done says the
        // same thing in its own words, so it is not repeated there.
        Rectangle {
            id: noticeBox
            objectName: "stNotice"
            visible: win.st.notice.length > 0 && !(win.wiz.step === "done" && win.st.notice === win.wiz.doneText)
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
                primary: true
                text: "OK"
                onClicked: win.st.dismissNotice()
            }
        }

        // One step at a time.
        Item {
            id: body
            anchors { top: noticeBox.bottom; topMargin: Theme.space2; bottom: footer.top; bottomMargin: Theme.space2
                      left: parent.left; right: parent.right; leftMargin: Theme.space3; rightMargin: Theme.space3 }
            SyncStepSetup {
                anchors.fill: parent
                visible: win.wiz.step === "setup"
                st: win.st
                running: win.running
            }
            SyncStepDrums {
                anchors.fill: parent
                visible: win.wiz.step === "drums"
                drums: win.st.drums
                running: win.running
            }
            SyncStepReview {
                anchors.fill: parent
                visible: win.wiz.step === "review"
                st: win.st
                running: win.running
                drumsHeight: win.drumsBase + (win.st.rows.length > 0 ? win.extraH / 2 : win.extraH)
            }
            SyncStepDone {
                anchors.fill: parent
                visible: win.wiz.step === "done"
                st: win.st
                wiz: win.wiz
            }
        }

        // Back on the left; the progress, Cancel and the step's one primary on the right.
        Item {
            id: footer
            anchors { bottom: parent.bottom; bottomMargin: Theme.space3; left: parent.left; right: parent.right
                      leftMargin: Theme.space3; rightMargin: Theme.space3 }
            height: 30
            SButton {
                objectName: "stBack"
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                visible: win.wiz.step === "drums" || win.wiz.step === "review"
                text: "‹ Back"
                available: win.wiz.canBack
                onClicked: if (available) win.wiz.back()
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: Theme.space2
                Text {
                    objectName: "stProgress"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: win.st.state === "analysing"
                    text: win.st.progressText
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                SButton {
                    objectName: "stCancel"
                    text: "Cancel"
                    visible: win.st.state === "analysing"
                    available: visible
                    onClicked: if (available) win.st.cancel()
                }
                SButton {
                    objectName: "stSetTempo"
                    text: "Set session tempo"
                    visible: (win.wiz.step === "review" || win.wiz.step === "done") && win.st.canSetTempo
                    available: win.st.canSetTempo
                    onClicked: if (available) win.st.setSessionTempo()
                }
                SButton {
                    objectName: "stNext"
                    text: "Next ›"
                    visible: win.wiz.canNext
                    onClicked: win.wiz.next()
                }
                SButton {
                    objectName: "stAnalyse"
                    primary: true
                    text: "Analyse"
                    visible: win.wiz.step === "setup"
                    active: true
                    available: win.st.canAnalyse
                    onClicked: if (available) win.st.analyse()
                }
                SButton {
                    objectName: "stConfirmAnalyse"
                    primary: true
                    text: "Confirm and analyse"
                    visible: win.wiz.step === "drums"
                    active: true
                    available: !win.running && win.st.drums.kit.length > 0
                    onClicked: if (available) win.wiz.confirmAndAnalyse()
                }
                // Only here, in Review, and only with nothing in its way.
                SButton {
                    objectName: "stApply"
                    primary: true
                    text: "Apply"
                    visible: win.wiz.step === "review"
                    active: true
                    available: win.st.canApply && win.st.applyBlocker.length === 0
                    onClicked: if (available) win.st.apply()
                }
                SButton {
                    objectName: "stDoneClose"
                    text: "Close"
                    visible: win.wiz.step === "done"
                    active: true
                    onClicked: win.close()
                }
            }
        }
    }
}
