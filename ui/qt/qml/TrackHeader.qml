// SPDX-License-Identifier: GPL-3.0-or-later
//
// One track's header in the Edit window: name, colour, I/O chips, the
// playlist menu, record/input/solo/mute, automation mode and meter. `owner` is
// the EditWindow that owns the models, so the header stays a view of them.
import QtQuick
import Sonora

Rectangle {
    id: header
    objectName: "trackHeader" + index
    required property var owner
    required property int index
    required property string modelData
    signal inputPickRequested(Item at, int row)
    // Medium and taller: the name has a row of its own and the chips another.
    // Small keeps the single top row, the name giving way to the buttons.
    readonly property bool roomy: height >= 60
    // Mini and small: one row, the name and R I S M, nothing that would be
    // cut (the two rows of a taller header ran into each other at this height).
    readonly property bool compact: height < 46
    // Jumbo and taller: the row has the room, so the fader is there without
    // asking the track list's Header chips for it.
    readonly property bool tall: height >= 170
    signal heightMenuRequested(int track, real x, real y)
    // In a group: the buttons say how to move this track alone.
    readonly property bool grouped: (owner.session.trackGroupTags[index] || []).length > 0
    // Large and taller: the bands the track list's Header chips switch on.
    readonly property bool large: height >= 96
    readonly property int views: owner.headerViews
    readonly property bool showChips: !roomy || !large || (views & 1) !== 0
    // Three rows of controls a pixel apart, the last one clear of the
    // separator: under 66 px they only fit with 18 px controls.
    readonly property int rowH: compact || height >= 66 ? 20 : 18
    readonly property int row1Y: height >= 66 ? 2 : 1
    readonly property int chipsY: row1Y + rowH + 1
    readonly property int controlsY: large ? chipsY + (showChips ? rowH + 1 : 0) : height - rowH - 2
    // A band is drawn only where the row holds it whole: one that spilled
    // out would be painted over by the next track.
    function fits(y, h) { return y + h <= height - 2 }
    readonly property int faderY: controlsY + rowH + 1 + (consoleOwnRow ? 17 : 0)
    readonly property bool showFader: large && ((views & 8) !== 0 || tall) && fits(faderY, 10)
    // The pan, under the fader, where the row is tall enough for both.
    readonly property int panY: faderY + (showFader ? 11 : 0)
    readonly property bool showPan: tall && fits(panY, 30)
    // The console strip's top (ADR-0387): trim, phase, HPF and LPF in one
    // row on a tall audio header; the switches alone, a right-click for the
    // rest, from Medium up: beside the I/O chips, or on a row of their own
    // where those are off.
    readonly property bool hasConsole: kind === "audio" && typeof trackFilters !== "undefined"
                                       && trackFilters !== null
    readonly property bool showFilters: tall && hasConsole && fits(filtersY, 36)
    readonly property bool showSwitches: roomy && !tall && hasConsole
    readonly property bool consoleOwnRow: showSwitches && !showChips
    readonly property int filtersY: panY + (showPan ? 31 : 0)
    readonly property int insertsY: filtersY + (showFilters ? 37 : 0)
    readonly property bool showInserts: large && (views & 2) !== 0 && fits(insertsY, 14)
    readonly property int sendsY: insertsY + (showInserts ? 15 : 0)
    readonly property bool showSends: large && (views & 4) !== 0 && fits(sendsY, 14)
    readonly property string kind: row.kind !== undefined ? row.kind : "audio"
    readonly property bool stereo: (row.channels || 1) >= 2
    readonly property real bandWidth: width - 2 * Theme.space3 - 8
    readonly property bool selected: owner.session.selectedTracks.indexOf(index) >= 0
    readonly property var row: owner.session.trackRows[index] || ({})
    readonly property bool armed: owner.shell.engineAlive && owner.shell.armed[index] === true
    y: owner.rowTop(index) - owner.session.scrollY
    width: Theme.trackHeaderWidth
    // Its own height, and none when hidden (ADR-0106).
    height: row.height !== undefined ? row.height : owner.session.trackHeight
    visible: row.hidden !== true && y + height >= 0 && y <= parent.height
    color: selected ? Theme.raised : Theme.panel
    // Over the rows below while a list or a tooltip of its own drops there.
    z: headerAutoMode.open || headerSwitches.popoverOpen ? 100 : controlsRow.hovered || headerSwitches.hovered || takesButton.hovered || autoLanes.hovered ? 1 : 0
    // The one-letter buttons say what they are to a pointer that rests on them.
    readonly property int tipDelay: 700

    // Right-click, as Pro Tools' track name menu: the track
    // is selected and the Track menu acts on it.
    // A left click is Pro Tools' name click (Shift extends, Ctrl toggles);
    // a drag moves the selected tracks, or this one, to the row the line shows.
    MouseArea {
        objectName: "trackNameArea" + header.index
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property real pressY: 0
        property bool dragged: false
        onPressed: (mouse) => { pressY = mouse.y; dragged = false }
        onPositionChanged: (mouse) => {
            if (!(mouse.buttons & Qt.LeftButton)) return
            if (!dragged && Math.abs(mouse.y - pressY) < 6) return
            dragged = true
            owner.dropBefore = owner.dropRow(header.y + mouse.y + owner.session.scrollY)
        }
        onReleased: {
            if (dragged && owner.dropBefore >= 0)
                owner.session.dropTracks(header.index, owner.dropBefore)
            owner.dropBefore = -1
        }
        onCanceled: { dragged = false; owner.dropBefore = -1 }
        onClicked: (mouse) => {
            if (dragged) return
            if (mouse.button === Qt.LeftButton)
                owner.session.clickTrack(header.index, mouse.modifiers)
            else if (!header.selected)
                owner.session.selectTrack(header.index)
            if (mouse.button === Qt.RightButton) {
                const p = mapToItem(null, mouse.x, mouse.y)
                owner.trackMenuRequested(p.x, p.y, header.index)
            }
        }
        // Pro Tools: a double-click on the name renames the track.
        onDoubleClicked: (mouse) => {
            if (mouse.button === Qt.LeftButton &&
                mouse.y <= headerName.y + headerName.height + Theme.space1 &&
                mouse.x <= headerName.x + headerName.width)
                owner.shell.invoke("track.rename", header.index)
        }
    }
    // The track's colour, as its regions wear it; a click
    // opens the palette on it.
    Rectangle {
        objectName: "trackColour" + header.index
        width: 3; height: parent.height - 2
        color: Theme.paletteColour(owner.session.trackColours[header.index] || 0)
        MouseArea {
            width: 10; height: parent.height
            onClicked: {
                owner.session.selectTrack(header.index)
                owner.shell.invoke("track.colour", header.index)
            }
        }
    }
    // The group's colour, on the leading edge of the name row beside the
    // track's own colour; the name keeps its own colour (ADR-0297).
    Rectangle {
        objectName: "headerGroupBar" + header.index
        visible: headerGroups.barColour >= 0
        x: 3; y: 1
        width: 4; height: 22
        color: headerGroups.barColour >= 0 ? Theme.paletteColour(headerGroups.barColour) : "transparent"
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 1; color: Theme.borderSubtle
    }
    Rectangle {
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
        width: 1; color: Theme.borderSubtle
    }
    // The kind, and mono or stereo, left of the name.
    KindBadge {
        objectName: "kindBadge" + header.index
        visible: header.roomy
        x: Theme.space3; y: header.row1Y + Math.round((header.rowH - height) / 2)
        kind: header.kind
        stereo: header.stereo
    }
    // Pro Tools marks a selected track by its name plate.
    Rectangle {
        objectName: "trackNamePlate" + header.index
        visible: header.selected
        x: headerName.x - 3; y: headerName.y - 1
        width: Math.min(headerName.contentWidth, headerName.width) + 6
        height: headerName.height + 2
        radius: Theme.radiusSmall
        color: Theme.accent
    }
    Text {
        id: headerName
        objectName: "trackName" + header.index
        x: Theme.space3 + (header.roomy ? Theme.kindBadgeSize + Theme.space1 : 0)
        y: header.compact ? Math.max(0, Math.round((header.height - height) / 2))
                          : header.row1Y + Math.round((header.rowH - height) / 2)
        // Gives way first: the buttons after it keep their labels. From
        // Medium height it has the row to itself, up to the playlist menu.
        width: Math.max(0, (header.compact ? controlsRow.x
                            : header.roomy ? (headerGroups.visible ? headerGroups.x : playlistSelector.x)
                                           : inButton.x) - Theme.space1 - x)
        elide: Text.ElideRight
        text: header.modelData
        color: header.selected ? Theme.textOnAccent : Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
    }
    // The track's other playlists, the takes of a comp: a click
    // shows them as lanes under the track (ADR-0031, ADR-0049).
    // Only where there are takes; without them it has no width.
    SButton {
        id: takesButton
        objectName: "takes" + header.index
        visible: (header.row.takes || 0) > 0 && !header.compact
        x: autoLanes.x - width - (visible ? Theme.space1 : 0)
        y: header.row1Y
        implicitWidth: visible ? 22 : 0; implicitHeight: header.rowH
        fontPx: Theme.textCaption
        active: header.row.lanesShown === true
        text: "\u2261" + (header.row.takes || 0)
        tip: (active ? "Hide" : "Show") + " the takes as lanes under the track"
        tipDelay: header.tipDelay
        onClicked: owner.shell.invoke("comp.toggle_lanes", header.index)
    }
    // The disclosure triangle: this track's automation lanes
    // (ADR-0027), a lane for each parameter the model
    // automates, shown under the row.
    SButton {
        id: autoLanes
        objectName: "autolanes" + header.index
        visible: header.row.canShow === true && !header.compact
        // Hidden, it gives its room to the playlist menu.
        x: parent.width - Theme.space3 - 14 - (visible ? 18 : 0)
        y: header.row1Y
        implicitWidth: 18; implicitHeight: header.rowH
        fontPx: Theme.textCaption
        active: header.row.shown === true
        text: header.row.shown === true ? "▾" : "▸"
        tip: (active ? "Hide" : "Show") + " the automation lanes"
        tipDelay: header.tipDelay
        onClicked: owner.session.toggleAutolanes(header.index)
    }
    // Top row, right to left: the disclosure triangle, the
    // playlist menu (with the take count), Out, In, and the
    // track name taking what is left. Only the name elides.
    TrackInputButton {
        id: inButton
        objectName: "editTrackInput" + header.index
        compact: true
        visible: header.showChips && !header.compact && info !== null && info.audio === true
        x: header.roomy ? Theme.space3 : outButton.x - Theme.space1 - width
        y: header.roomy ? header.chipsY : header.row1Y
        width: visible ? Math.min(implicitWidth, header.showSwitches ? 48 : header.roomy ? 84 : 48) : 0; implicitHeight: header.rowH
        io: owner.io
        row: header.index
        onPickRequested: (at, r) => header.inputPickRequested(at, r)
    }
    TrackOutputButton {
        id: outButton
        objectName: "editTrackOutput" + header.index
        compact: true
        visible: header.showChips && !header.compact && info !== null && info.sends === true
        x: header.roomy ? (inButton.visible ? inButton.x + inButton.width + Theme.space1 : Theme.space3)
                        : playlistSelector.x - Theme.space1 - width
        y: header.roomy ? header.chipsY : header.row1Y
        width: Math.min(implicitWidth, header.showSwitches ? 48 : header.roomy ? 78 : 58); implicitHeight: header.rowH
        sends: owner.sends
        io: owner.io
        row: header.index
    }
    // The playlist menu: the name above is the track's; the
    // playlist it plays is named in the hint. A click opens
    // the playlist menu.
    SButton {
        id: playlistSelector
        objectName: "playlistSelector" + header.index
        visible: !header.compact
        readonly property string hint: "Playlist: " + (owner.session.playlistNames[header.index] || "")
        x: takesButton.x - Theme.space1 - width
        y: header.row1Y
        implicitWidth: 16
        implicitHeight: header.rowH
        bold: false
        fontPx: Theme.textCaption
        text: "\u25BE"
        Accessible.name: hint
        onClicked: {
            owner.session.selectTrack(header.index)
            const p = mapToItem(null, 0, height)
            owner.playlistMenuRequested(header.index, p.x, p.y)
        }
        HoverHandler { id: playlistHover }
        Rectangle {
            objectName: "playlistHint" + header.index
            visible: playlistHover.hovered
            z: 10
            y: parent.height + 2
            x: Math.min(0, header.width - 14 - width - parent.x)
            width: hintText.implicitWidth + 2 * Theme.space2
            height: hintText.implicitHeight + Theme.space1
            color: Theme.raised; border.color: Theme.borderSubtle; radius: Theme.radius
            Text {
                id: hintText
                anchors.centerIn: parent
                text: playlistSelector.hint
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }
    }
    // The groups the track is in (ADR-0287): the same chips as a Mix strip, on
    // the name row left of the playlist menu. The name gives way to them, so
    // they always have room; they used to sit at the right end of the controls
    // row, where they were hidden or crowded the buttons at this width.
    GroupTags {
        id: headerGroups
        objectName: "headerGroupTags" + header.index
        chipWidth: 22
        visible: header.roomy && groups.length > 0
        x: playlistSelector.x - Theme.space1 - width
        y: playlistSelector.y + (playlistSelector.height - height) / 2
        groups: header.owner.session.trackGroupTags[header.index] || []
        onGroupClicked: (g) => header.owner.groupClicked(g)
        onMenuRequested: (g, at) => header.owner.groupMenuRequested(g, at)
    }
    Row {
        id: controlsRow
        // Compact: at the right of the one row, level with the name.
        x: header.compact ? header.width - 14 - Theme.space1 - width : Theme.space3
        y: header.compact ? Math.max(1, Math.round((header.height - header.rowH) / 2)) : header.controlsY
        spacing: Theme.space1
        readonly property bool hovered: armButton.hovered || inputButton.hovered
                                        || soloButton.hovered || muteButton.hovered
        RecordArmButton {
            id: armButton
            implicitWidth: 24; implicitHeight: header.rowH
            objectName: "arm" + header.index
            tip: header.grouped ? "Record enable. Ctrl+Shift: this track only" : "Record enable"
            tipDelay: header.tipDelay
            armed: header.armed
            safe: owner.session.recordSafes[header.index] === true
            padlockName: "editRecordSafe" + header.index
            available: owner.shell.engineAlive
            onClicked: (m) => owner.shell.armClick(header.index, m.modifiers,
                                                  owner.session.selectedTracksFor(header.index))
        }
        SButton {
            id: inputButton
            tip: "Input monitor: hear the input, not the track"
            tipDelay: header.tipDelay
            text: "I"; implicitWidth: 24; implicitHeight: header.rowH
            objectName: "editInput" + header.index
            active: owner.session.inputMonitors[header.index] === true
            activeColour: Theme.input
            onClicked: (m) => owner.session.inputClick(header.index, m.modifiers)
        }
        SoloButton {
            id: soloButton
            tipDelay: header.tipDelay
            implicitWidth: 24; implicitHeight: header.rowH
            soloed: owner.session.solos[header.index] === true
            safe: owner.session.soloSafes[header.index] === true
            padlockName: "editSoloSafe" + header.index
            objectName: "editSolo" + header.index
            tip: "Solo. Shift: only this one. Alt: every track. Ctrl: solo safe" + (header.grouped ? ". Ctrl+Shift: this track only" : "")
            onClicked: (m) => {
                if (owner.mixer === null || !owner.mixer.soloClick(header.index, m.modifiers))
                    owner.shell.invoke("track.toggle_solo", header.index)
            }
        }
        SButton {
            id: muteButton
            text: "M"; implicitWidth: 24; implicitHeight: header.rowH
            objectName: "editMute" + header.index
            tip: "Mute" + (header.grouped ? ". Ctrl+Shift: this track only" : "")
            tipDelay: header.tipDelay
            active: owner.session.mutes[header.index] === true
            activeColour: Theme.mute
            onClicked: owner.shell.invoke("track.toggle_mute", header.index)
        }
        // The automation mode, as on the Mix strip, so a lane
        // can be armed to write without leaving the Edit window.
        AutomationModeButton {
            id: headerAutoMode
            objectName: "editAutoMode" + header.index
            visible: owner.mixer !== null && !header.compact
            width: 38; height: header.rowH
            shell: owner.shell
            mixer: owner.mixer
            track: header.index
            mode: header.index < owner.session.automationModes.length
                  ? owner.session.automationModes[header.index] : "Read"
        }
        Text {
            objectName: "headerGain" + header.index
            readonly property bool laneFader: owner.mixer !== null
                                              && owner.mixer.faderLanes[header.index] === true
            visible: !header.compact
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: Theme.space1
            // No unit: the automation selector took its room.
            text: owner.session.gainText(laneFader ? owner.mixer.faderLaneGains[header.index]
                                                   : owner.session.gains[header.index] || 0)
            // A value, not a caption: it keeps a value's contrast.
            color: !laneFader ? (header.selected ? Theme.text : Theme.textSecondary)
                   : headerAutoMode.mode === "Read" ? Theme.automationRead : Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
        }
    }
    // Large and taller, what the track list's Header chips switched on: a
    // mini fader, the inserts A-E and the sends A-E. The inserts and sends
    // are read here and edited in Mix, which owns the browsers they open.
    HeaderFader {
        visible: header.showFader
        x: Theme.space3; y: header.faderY
        width: header.bandWidth
        owner: header.owner
        track: header.index
    }
    HeaderPan {
        visible: header.showPan
        x: Theme.space3; y: header.panY
        width: header.bandWidth
        owner: header.owner
        track: header.index
        stereo: header.stereo
        selected: header.selected
    }
    StripFilters {
        objectName: "headerFilters" + header.index
        visible: header.showFilters
        z: popoverOpen ? 50 : 0
        x: Theme.space3; y: header.filtersY
        width: header.bandWidth
        filters: header.showFilters ? trackFilters : null
        track: header.index
        oneRow: true
    }
    HeaderConsole {
        id: headerSwitches
        objectName: "headerConsole" + header.index
        visible: header.showSwitches
        z: popoverOpen ? 50 : 0
        x: header.consoleOwnRow ? Theme.space3 : header.width - 14 - 2 * Theme.space1 - 18 - width
        y: header.consoleOwnRow ? header.controlsY + header.rowH + 1 : header.chipsY
        width: implicitWidth
        height: header.consoleOwnRow ? 16 : header.rowH
        filters: header.hasConsole ? trackFilters : null
        track: header.index
    }
    HeaderInserts {
        objectName: "headerInserts" + header.index
        visible: header.showInserts && owner.inserts !== null
        x: Theme.space3; y: header.insertsY
        owner: header.owner
        track: header.index
        bandWidth: header.bandWidth
    }
    Row {
        objectName: "headerSends" + header.index
        visible: header.showSends && owner.sends !== null
        x: Theme.space3; y: header.sendsY
        spacing: 2
        Repeater {
            model: owner.sends === null ? 0 : 5
            HeaderCell {
                required property int index
                width: (header.bandWidth - 8) / 5
                info: owner.sends.strips[header.index] !== undefined
                      ? owner.sends.strips[header.index].slots[index]
                      : ({ present: false, letter: String.fromCharCode(65 + index) })
                label: info.present ? (info.pre ? "P " : "") + info.bus : info.letter
                onClicked: owner.session.setWindow("mix")
            }
        }
    }
    // Compact: one bar, no ticks, no label (the header is too short for them).
    LevelMeter {
        source: owner.shell
        channel: header.index
        channels: 1
        barWidth: 6
        showTicks: false
        showLabels: false
        leftName: "editMeter" + header.index
        anchors { right: parent.right; rightMargin: Theme.space2; top: parent.top; bottom: parent.bottom; margins: Theme.space1 }
        width: 6
    }
    // The height button, at the end of the I/O row (with that row switched off
    // the controls take its place), and the lower edge: drag it for any
    // height, right-click it for the named ones.
    SButton {
        objectName: "trackHeightButton" + header.index
        visible: header.roomy && header.showChips && owner.trackViewModel !== null
        x: header.width - 14 - Theme.space1 - width
        y: header.chipsY
        implicitWidth: 18; implicitHeight: header.rowH
        bold: false
        fontPx: Theme.textCaption
        text: "\u2195"
        tip: "Track height"
        tipDelay: header.tipDelay
        onClicked: {
            const p = mapToItem(null, 0, height)
            header.heightMenuRequested(header.index, p.x, p.y)
        }
    }
    TrackHeightEdge {
        objectName: "trackHeightEdge" + header.index
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        views: owner.trackViewModel
        track: header.index
        rowHeight: header.height
        onMenuRequested: (x, y) => header.heightMenuRequested(header.index, x, y)
    }
}
