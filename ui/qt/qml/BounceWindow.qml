// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Bounce Mix (ui.mixer.bounce): the mix, as playback plays it, written
// to one stereo file in the session's Bounced Files folder. Offline renders
// without playing it, running plug-in inserts in render hosts of its own when
// the engine can (ADR-0305), else not at all; Real time plays the session and
// records the master, inserts included. Loudness normalise opens on at -12 LUFS
// (owner, 2026-11-20; the wire default stays -16). How it ended is a held notice in the footer, kept until it is
// put away here; a refusal stays in the window until the next action.
import QtQuick
import Sonora

Rectangle {
    id: win
    required property ShellModel shell
    required property SessionModel session
    property Item mover: win
    property bool realTime: false
    property string file: "bwf"
    property int bits: 24
    property int rate: 0
    property string dither: "auto"
    property int kbps: 128
    property alias nameInput: nameInput
    // RANGE (ADR-0302): whole, selection, loop or custom; `range` is the plan
    // SessionModel::bounceRange() makes of them and the fields below, and what
    // Bounce sends. The title repeats it so the range is visible without
    // reading down. tailChoice -1 follows the range (see bounce_range.h).
    property string rangeKind: "whole"
    property string customStart: ""; property string customEnd: ""
    property int tailChoice: -1
    property string tailText: "3"
    property string prerollText: "2"
    property var range: session.bounceRange(rangeKind, customStart, customEnd, tailChoice,
                                            tailText, prerollText)
    readonly property string rangeLabel: range.label
    // Opus and Ogg Vorbis (ADR-0182) are encoded from the float render: they
    // have a bitrate, and no depth, rate or dither to choose.
    readonly property bool lossy: file === "opus" || file === "ogg" || file === "mp3"
    // MP3 (ADR-0263): CBR at mp3Kbps (320, 256 or 192), or LAME VBR quality
    // mp3Vbr (0 or 2) when it is not -1. 320 CBR is the default.
    property int mp3Kbps: 320
    property int mp3Vbr: -1
    property bool normalise: true
    property int targetLufs: -12

    // Bounce Source (ADR-0263): main, output (bus ids, decimal strings) or
    // tracks (indices, the selected ones pre-ticked); `each` is one file per
    // id. Only Main renders in real time: the engine records the live main
    // mix, so any other source is a solo copy that renders offline.
    property string sourceKind: "main"
    property var outputs: []
    property var outputsOn: []
    property var tracksOn: []
    property bool each: false
    property var activeInserts: []
    // Reasons (api::plugin_offline_ok) of the active inserts that run in real time only.
    property var realTimeOnly: []
    // True when Real time was chosen for the operator by offlineReason, so
    // it goes back to Offline once the reason is gone.
    property bool realTimeForced: false
    readonly property bool sourced: shell.bounceSourceAvailable
    readonly property bool eachOn: sourceKind !== "main" && each
    readonly property bool realTimeAllowed: sourceKind === "main"
    readonly property string offlineReason: offlineReasonText()
    readonly property bool offlineAllowed: offlineReason === ""
    readonly property bool legacyStems: shell.stemsAvailable && !shell.bounceSourceAvailable

    function refreshRange() {
        range = session.bounceRange(rangeKind, customStart, customEnd, tailChoice, tailText,
                                    prerollText)
    }
    function setRangeKind(kind) {
        rangeKind = kind
        refreshRange()
        // A Custom range starts from the one it replaces, to be edited.
        if (kind === "custom" && customStart === "" && customEnd === "" && range.ok) {
            customStart = range.startText
            customEnd = range.endText
            refreshRange()
        }
    }
    function setTail(on) {
        tailChoice = on ? 1 : 0
        refreshRange()
    }
    function resetRange() {
        customStart = ""
        customEnd = ""
        tailChoice = -1
        tailText = "3"
        prerollText = "2"
        rangeKind = session.bounceRangeDefault()
        refreshRange()
    }
    function sourceIds() {
        if (sourceKind === "output") return outputsOn
        const ids = []
        if (sourceKind === "tracks") {
            for (const i of tracksOn) ids.push(session.trackIdAt(i))
        }
        return ids
    }
    function sourceReady() {
        return sourceKind === "main" || sourceIds().length > 0
    }
    function refreshSource() {
        outputs = session.bounceOutputs()
        // A bus that went away is not bounced from.
        outputsOn = outputsOn.filter(id => outputs.some(o => o.id === id))
        activeInserts = session.bounceActiveInserts(sourceKind, sourceIds())
        realTimeOnly = session.bounceRealTimeOnlyInserts(sourceKind, sourceIds())
        applyOfflineRule()
    }
    // Why Offline cannot render this source, "" when it can (ADR-0305).
    function offlineReasonText() {
        if (activeInserts.length === 0) return ""
        if (eachOn) {
            return "One file each renders without plug-in inserts: freeze or commit the tracks with active inserts first."
        }
        if (!shell.bounceInsertsOffline) {
            return "Offline does not run plug-in inserts on this engine." + (realTimeAllowed ? " Real time is selected." : "")
        }
        return realTimeOnly.length > 0 ? realTimeOnly.join("; ") : ""
    }
    // Offline is the default; Real time only while Offline cannot render the
    // source, and it returns to Offline when that stops being true.
    function applyOfflineRule() {
        if (!offlineAllowed && realTimeAllowed && !realTime) {
            realTime = true
            realTimeForced = true
        } else if (offlineAllowed && realTimeForced) {
            realTime = false
            realTimeForced = false
        }
    }
    function chooseMode(rt) {
        realTimeForced = false
        realTime = rt
    }
    function setSource(kind) {
        sourceKind = kind
        if (kind === "main") each = false
        else if (kind === "tracks" && tracksOn.length === 0) tracksOn = session.selectedTracks
        // Real time records the live main mix; it cannot render another source.
        if (!realTimeAllowed) { realTime = false; realTimeForced = false }
        refreshSource()
    }
    function pickOutput(id) {
        if (sourceKind !== "output") outputsOn = []
        sourceKind = "output"
        if (!each) outputsOn = [id]
        else if (outputsOn.indexOf(id) >= 0) outputsOn = outputsOn.filter(x => x !== id)
        else outputsOn = outputsOn.concat([id])
        realTime = false
        realTimeForced = false
        refreshSource()
    }
    function toggleSourceTrack(i) {
        tracksOn = tracksOn.indexOf(i) < 0 ? tracksOn.concat([i]) : tracksOn.filter(x => x !== i)
        refreshSource()
    }
    function setEach(on) {
        each = on
        // Without one file each, a bus bounce is one bus.
        if (!on && outputsOn.length > 1) outputsOn = [outputsOn[0]]
        refreshSource()
    }
    function sourceSummary() {
        const where = "in " + (shell.bounceFilesFolder.length > 0 ? shell.bounceFilesFolder
                                                                   : "the Bounced Files folder")
        if (sourceKind === "main") return "One file: the main mix, " + where + "."
        if (sourceKind === "output") {
            const names = outputs.filter(o => outputsOn.indexOf(o.id) >= 0).map(o => o.name)
            if (names.length === 0) return "Choose a bus."
            return each
                ? names.length + " files, one per output (" + names.join(", ") + "), in a folder named after the file name, "
                  + where + "."
                : "One file: everything going out on " + names[0] + ", " + where + "."
        }
        const n = tracksOn.length
        if (n === 0) return "Tick at least one track."
        return each
            ? n + " files, one per track, in a folder named after the file name, " + where + "."
            : "One file: the " + n + (n === 1 ? " track" : " tracks summed") + ", " + where + "."
    }
    // The speed row: only in Offline, from 10 % on, and only once measured.
    function speedText() {
        const x = win.shell.bounceSpeed
        if (win.realTime || win.shell.bounceProgress < 0.1 || x <= 0) return ""
        return "Offline " + x.toFixed(1) + "x real time"
    }

    Connections {
        target: win.session
        function onContentChanged() { if (win.visible) { win.refreshSource(); win.refreshRange() } }
        function onSelectionChanged() { if (win.visible) win.refreshRange() }
    }

    property string stemsBy: "track"
    property var stemsOff: []   // indices of the tracks left out

    function toggleStemTrack(i) {
        const k = stemsOff.indexOf(i)
        stemsOff = k < 0 ? stemsOff.concat([i]) : stemsOff.filter(x => x !== i)
    }
    // The ids mix.stems names the checked tracks by.
    function stemsChecked() {
        const ids = []
        for (let i = 0; i < session.trackCount; ++i) {
            if (stemsOff.indexOf(i) < 0) ids.push(session.trackIdAt(i))
        }
        return ids
    }

    // FLAC and AIFF hold no 32-bit float.
    function setFile(f) {
        file = f
        if (bits === 32 && f !== "bwf" && f !== "wav") bits = 24
    }

    width: 420
    height: column.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    visible: session.bounceOpen
    // A track left out last time is not left out of the next session's export.
    // Per-session state resets when the window opens: the last source, the
    // ticked buses and the "one file each" choice are not carried over.
    onVisibleChanged: if (visible) {
        stemsOff = []
        shell.bounceStopOnDropout = false
        sourceKind = "main"
        outputsOn = []
        tracksOn = session.selectedTracks
        each = false
        resetRange()
        refreshSource()
        applyStartSource()
    }
    // Track > Bounce Tracks: the Tracks source with the selected tracks ticked,
    // only on an engine that has sources (else the menu item is off).
    function applyStartSource() {
        if (session.bounceStartSource !== "tracks" || !sourced) return
        tracksOn = session.selectedTracks
        setSource("tracks")
    }
    Connections {
        target: win.session
        function onBounceStartSourceChanged() { if (win.visible) win.applyStartSource() }
    }

    MouseArea { anchors.fill: parent }

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        spacing: Theme.space2

        Item {
            width: parent.width
            height: 22
            MouseArea {
                anchors.fill: parent
                property point grab
                onPressed: (m) => grab = Qt.point(m.x, m.y)
                onPositionChanged: (m) => {
                    const room = win.mover.parent
                    win.mover.x = Math.max(0, Math.min(room.width - win.width, win.mover.x + m.x - grab.x))
                    win.mover.y = Math.max(0, Math.min(room.height - win.height, win.mover.y + m.y - grab.y))
                }
            }
            Text {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                objectName: "bounceTitle"
                text: "Bounce Mix – " + win.rangeLabel
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "bounceClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                onClicked: win.shell.invoke("window.bounce", -1)
            }
        }

        BounceSourceBlock { owner: win }

        BounceRangeBlock { owner: win }

        Overline { text: "RENDER" }
        Row {
            spacing: Theme.space2
            SButton {
                objectName: "bounceOffline"
                text: "Offline"; implicitWidth: 120
                available: win.offlineAllowed
                active: !win.realTime
                onClicked: win.chooseMode(false)
            }
            SButton {
                objectName: "bounceRealTime"
                text: "Real time"; implicitWidth: 120
                available: win.realTimeAllowed
                active: win.realTime
                onClicked: win.chooseMode(true)
            }
        }
        Text {
            objectName: "bounceModeHelp"
            width: parent.width
            wrapMode: Text.Wrap
            text: "Offline renders the session without playing it and runs plug-in inserts, so no block can be missed. Real time plays the session and records what you hear."
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        Text {
            objectName: "bounceRealTimeWhy"
            visible: !win.realTimeAllowed
            width: parent.width
            wrapMode: Text.Wrap
            text: "Real time records the live main mix, so a bus or tracks bounce renders offline only."
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        BounceDropoutOption { owner: win }
        Text {
            objectName: "bounceOfflineReason"
            visible: text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: win.offlineReason
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }

        BounceFileBlock { owner: win }
        Overline { text: "SAVE TO" }
        Text {
            objectName: "bounceDestination"
            width: parent.width
            wrapMode: Text.Wrap
            text: "This session's Bounced Files folder. The file is not added to the session's tracks."
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }

        Rectangle {
            width: parent.width
            height: 24
            radius: Theme.radiusSmall
            color: Theme.window
            border.color: nameInput.activeFocus ? Theme.accent : Theme.borderStrong
            TextInput {
                id: nameInput
                objectName: "bounceName"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                color: Theme.text
                selectionColor: Theme.selectionFill
                selectedTextColor: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                onActiveFocusChanged: win.shell.setTextEntry(activeFocus)
                Keys.onEscapePressed: focus = false
                Keys.onReturnPressed: startButton.clicked(null)
                Keys.onEnterPressed: startButton.clicked(null)
                Text {
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    visible: nameInput.text.length === 0 && !nameInput.activeFocus
                    text: "File name (default: the session's name and Bounce)"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
            }
        }

        Overline { text: "LOUDNESS" }
        Row {
            spacing: Theme.space2
            SButton {
                objectName: "bounceNormalise"
                text: "Normalise"; implicitWidth: 96
                available: !win.eachOn
                active: win.normalise && !win.eachOn
                onClicked: win.normalise = !win.normalise
            }
            SButton {
                objectName: "bounceTargetDown"
                text: "−"; implicitWidth: 24; implicitHeight: 24
                available: win.normalise && !win.eachOn && win.targetLufs > -30
                onClicked: if (win.targetLufs > -30) win.targetLufs -= 1
            }
            Rectangle {
                width: 80; height: 24
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.borderSubtle
                opacity: win.normalise && !win.eachOn ? 1.0 : 0.45
                Text {
                    objectName: "bounceTargetValue"
                    anchors.centerIn: parent
                    text: win.targetLufs + " LUFS"
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }
            }
            SButton {
                objectName: "bounceTargetUp"
                text: "+"; implicitWidth: 24; implicitHeight: 24
                available: win.normalise && !win.eachOn && win.targetLufs < -6
                onClicked: if (win.targetLufs < -6) win.targetLufs += 1
            }
        }
        Text {
            objectName: "bounceNormaliseHint"
            width: parent.width
            wrapMode: Text.Wrap
            text: win.eachOn
                  ? "Does not apply to one file each: stems are never normalised."
                  : "Normalise applies one gain to reach the target and never raises peaks past -1 dBFS: a mix without a limiter may end below -12 LUFS."
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }

        BounceStemsBlock { owner: win }

        // --- progress ---
        Rectangle {
            objectName: "bounceProgress"
            visible: win.shell.bounceState === 0
            width: parent.width
            height: 8
            radius: 4
            color: Theme.sunken
            border.color: Theme.borderSubtle
            Rectangle {
                width: Math.max(0, parent.width * win.shell.bounceProgress)
                height: parent.height
                radius: 4
                color: Theme.accent
            }
        }
        Text {
            objectName: "bounceSpeed"
            visible: win.shell.bounceState === 0 && text.length > 0
            width: parent.width
            horizontalAlignment: Text.AlignRight
            text: win.speedText()
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }

        Row {
            spacing: Theme.space2
            SButton {
                id: startButton
                objectName: "bounceStart"
                text: win.realTime ? "Bounce in real time" : "Bounce"
                implicitWidth: win.realTime ? 160 : 96
                available: win.shell.bounceAvailable && !win.shell.bounceRunning && win.sourceReady()
                           && win.range.ok && (win.realTime || win.offlineAllowed)
                onClicked: {
                    if (win.sourced) {
                        win.shell.startBounceFrom(win.realTime, win.file, win.bits, win.rate,
                                                  win.dither, win.normalise && !win.eachOn,
                                                  win.targetLufs, nameInput.text,
                                                  win.file === "mp3" ? win.mp3Kbps : win.kbps,
                                                  win.file === "mp3" ? win.mp3Vbr : -1,
                                                  win.sourceKind, win.sourceIds(), win.each,
                                                  win.range.start, win.range.end, win.range.preroll)
                    } else {
                        win.shell.startBounce(win.realTime, win.file, win.bits, win.rate,
                                              win.dither, win.normalise, win.targetLufs,
                                              nameInput.text, win.kbps, win.range.start,
                                              win.range.end, win.range.preroll)
                    }
                    nameInput.focus = false
                }
            }
            SButton {
                objectName: "bounceCancel"
                text: "Cancel"; implicitWidth: 80
                available: win.shell.bounceRunning
                onClicked: win.shell.cancelBounce()
            }
            SButton {
                objectName: "bounceDismiss"
                text: "Dismiss"; implicitWidth: 80
                visible: win.shell.bounceResult.length > 0
                onClicked: win.shell.dismissBounce()
            }
        }

        // How the last one ended (also a held notice in the footer): its path,
        // Open folder, Copy, and a dropout list (ADR-0306).
        BounceResult { owner: win }
        Text {
            objectName: "bounceRefusal"
            width: parent.width
            visible: text.length > 0
            wrapMode: Text.Wrap
            text: win.shell.bounceRefusal
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
        // A bounce is refused while a clip it renders is silent (ADR-0301):
        // the engine names the files; this opens the list that locates them.
        SButton {
            objectName: "bounceLocateMissing"
            visible: win.shell.bounceRefusal.length > 0 && typeof missingMedia !== "undefined"
                     && missingMedia.count > 0
            text: "Locate missing audio..."
            implicitHeight: 24
            onClicked: missingMedia.listOpen = true
        }
        Text {
            width: parent.width
            visible: !win.shell.bounceAvailable
            wrapMode: Text.Wrap
            text: "This engine cannot bounce."
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
