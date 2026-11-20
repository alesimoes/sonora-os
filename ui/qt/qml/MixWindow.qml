// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window: one strip per track, in the Edit window's order, and the
// 2-channel monitor bus (session-format.md, "monitor_bus") at the right.
//
// The mix is session state, and on the engine it is what the monitor bus
// plays (ADR-0009). The line above the strips says what is live and what
// the meters read (MixModel::note): on the built-in fake engine nothing is
// heard, and a fader that looked live and was not would be a control that
// lies.
//
// Inserts (ADR-0012 checklist 6): each strip's slots A to J, the plugin
// chooser, the parameter panel and the slot menu are drawn here, over the
// strips; a slot dragged to another strip is dropped through `dragLayer`.
// The session's delay compensation reads at the top right, in `alarm` when
// the inserts need more than its maximum.
//
// Sends and aux buses (ADR-0022): five send slots on every strip, A-E or
// F-J as the bank switch at the top says, as Pro Tools' Mix window views;
// the aux buses' return strips after the tracks, "+ Bus" adding one; the
// bus chooser and the send window drawn here, over the strips.
import QtQuick
import Sonora

Rectangle {
    id: mix
    required property ShellModel shell
    required property SessionModel session
    // The shell feeds every meter, so it is told where they read.
    function syncMeterPoint() {
        if (mix.mixer !== null) mix.shell.setMeterPostFader(mix.mixer.meterPoint === "post")
    }
    Component.onCompleted: syncMeterPoint()
    Connections {
        target: mix.mixer
        function onMeterPointChanged() { mix.syncMeterPoint() }
    }
    property InsertModel inserts: null
    property SendModel sends: null
    property IoSetupModel io: null
    property MixModel mixer: null
    // The master's loudness (LoudnessModel); null where it is not wired.
    property LoudnessModel loudness: null
    // A group chip on a strip: select its members, or open its menu.
    signal groupClicked(int group)
    signal groupMenuRequested(int group, Item at)
    // The Groups list's Edit Group...: the shell opens the dialog.
    signal editGroupRequested(int group)
    readonly property int auxCount: sends !== null ? sends.auxes.length : 0
    // VCA masters and folders (ADR-0048): the strips' places along the
    // window, a closed folder being one card and its tracks none.
    readonly property var vcaList: mixer !== null ? mixer.vcas : []
    readonly property int slotCount: mixer !== null ? mixer.slotCount : session.trackCount
    function slotOf(i) {
        return mixer !== null && i < mixer.trackSlots.length ? mixer.trackSlots[i] : i
    }
    // Clicking the bank in use collapses the sends; the other one, or the
    // collapsed sends' switch, shows that bank.
    function pickSends(first) {
        const shown = mixer === null || mixer.showSends
        if (shown && sends.bank === first && mixer !== null) {
            mixer.showSends = false
            return
        }
        sends.setBank(first)
        if (mixer !== null) mixer.showSends = true
    }
    color: Theme.window

    // Which strips the Mix window draws (ADR-0130, ADR-0297). A track's strip
    // follows the Edit window's rows: TrackViewModel is the one place that
    // says a track is hidden, so Hide, Show Only and Show All act on both
    // windows at once. This window keeps only what the Edit window has no row
    // for, in `hiddenIds`: "a0" aux bus, "v1" VCA. The master is pinned and
    // has no key. A hidden strip stays in its model, so it plays, meters and
    // counts in groups, VCAs and solo; only its card goes, and the cards
    // after it close up.
    property var views: typeof trackViews !== "undefined" ? trackViews : null
    property var hiddenIds: ({})
    // One flag per track, from the view model; re-read when its views change.
    readonly property var trackHidden: {
        const out = []
        if (views === null) return out
        for (const r of views.rows) out.push(r.hidden === true)
        return out
    }
    // A bus an Out pick made (ADR-0273) has no strip: it is the device
    // output, not a bus the operator made, so its card is never drawn.
    function isImplicitAux(i) {
        return sends !== null && i < sends.auxes.length && sends.auxes[i].implicit === true
    }
    function isHidden(key) {
        if (key[0] === "t") return trackHidden[parseInt(key.substring(1))] === true
        return hiddenIds[key] === true || (key[0] === "a" && isImplicitAux(parseInt(key.substring(1))))
    }
    // A track key goes to the view model (a refusal, an armed track, is held
    // there); a bus or VCA key is this window's own.
    function setStripHidden(key, hidden) {
        if (!/^[tav][0-9]+$/.test(key) || isHidden(key) === hidden) return
        if (key[0] === "t") {
            if (views !== null) views.setHiddenHeld(parseInt(key.substring(1)), hidden)
            return
        }
        const h = Object.assign({}, hiddenIds)
        if (hidden) h[key] = true; else delete h[key]
        hiddenIds = h
    }
    function setKindHidden(kind, hidden) {
        const n = kind === "t" ? session.trackCount : kind === "a" ? auxCount : vcaCount
        for (let i = 0; i < n; ++i) setStripHidden(kind + i, hidden)
    }
    function showAllLocal() { hiddenIds = ({}) }
    function showAll() {
        showAllLocal()
        if (views !== null && views.hiddenCount > 0) views.showAllHeld()
    }
    // A strip name dragged to `x` along the strips lands before the first
    // shown track strip whose middle is right of it, or after the last.
    property int dropBefore: -1
    function stripShown(i) { return slotOf(i) >= 0 && !isHidden("t" + i) }
    function dropStrip(x) {
        const w = mix.stripWidth
        for (let i = 0; i < session.trackCount; ++i) {
            if (stripShown(i) && x < column(slotOf(i)) * w + w / 2) return i
        }
        return session.trackCount
    }
    function dropX(before) {
        const w = mix.stripWidth
        if (before >= 0 && before < session.trackCount) return column(slotOf(before)) * w
        let right = 0
        for (let i = 0; i < session.trackCount; ++i)
            if (stripShown(i)) right = Math.max(right, (column(slotOf(i)) + 1) * w)
        return right
    }
    readonly property int vcaCount: vcaList.length
    // The places of the cards that are hidden and would have been drawn.
    readonly property var hiddenSlots: {
        const out = []
        for (let i = 0; i < trackHidden.length; ++i) {
            if (trackHidden[i] && slotOf(i) >= 0) out.push(slotOf(i))
        }
        for (const k of Object.keys(hiddenIds)) {
            const i = parseInt(k.substring(1))
            out.push(k[0] === "a" ? slotCount + i : slotCount + auxCount + i)
        }
        for (let a = 0; a < auxCount; ++a) {
            if (isImplicitAux(a) && hiddenIds["a" + a] !== true) out.push(slotCount + a)
        }
        return out
    }
    readonly property int hiddenCount: Object.keys(hiddenIds).length + trackHidden.filter(h => h).length
    // The column of the card at `slot`: the hidden cards before it close up.
    function column(slot) {
        let n = 0
        for (const h of hiddenSlots) if (h < slot) ++n
        return Math.max(slot, 0) - n
    }
    // Indices shift when a strip is added or removed: nothing stays hidden
    // under another strip's name.
    readonly property int trackTotal: session.trackCount
    onTrackTotalChanged: showAllLocal()
    onAuxCountChanged: showAllLocal()
    onVcaCountChanged: showAllLocal()
    Connections {
        target: mix.session
        function onSessionOpened() { mix.showAllLocal() }
    }

    // The Groups list of the Edit window, again: one instance per window, the
    // session holds the state (open or folded, groups, hidden tracks).
    GroupsList {
        id: mixGroups
        objectName: "mixGroupsList"
        open: mix.width >= 1600
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
        session: mix.session
        shell: mix.shell
        views: mix.views
        onEditGroupRequested: (g) => mix.editGroupRequested(g)
    }
    Text {
        id: note
        objectName: "mixNote"
        anchors { left: mixGroups.right; right: groupControls.left; top: parent.top; margins: Theme.space3; leftMargin: Theme.space4 }
        elide: Text.ElideRight
        text: (mix.inserts !== null && mix.inserts.pluginsDisabled
               ? "This engine hosts no plugins yet: inserts are kept with the session and do not run. "
               : "")
              + (mix.mixer !== null ? mix.mixer.note : "Mix state is kept with the session.")
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    // Groups (ADR-0041): Group makes one of the selected tracks; the others
    // act on the group of the selected track and say so when it is in none.
    Row {
        id: groupControls
        objectName: "groupControls"
        anchors { right: viewControls.left; rightMargin: Theme.space3; top: parent.top; topMargin: Theme.space1 }
        spacing: 2
        visible: mix.mixer !== null
        width: visible ? implicitWidth : 0
        readonly property int sel: mix.session.selectedTrack
        readonly property int group: mix.mixer !== null && sel >= 0 && sel < mix.mixer.trackGroups.length
                                     ? mix.mixer.trackGroups[sel] : -1
        SButton {
            objectName: "mixGroupsToggle"
            text: "Groups"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.session.groupsListOpen
            onClicked: mix.session.groupsListOpen = !mix.session.groupsListOpen
        }
        SButton {
            objectName: "groupNew"
            text: "Group"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.shell.invoke("group.new", -1)
        }
        SButton {
            objectName: "groupSuspend"
            text: "Suspend"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: groupControls.group >= 0 && mix.mixer.groupSuspended[groupControls.group] === true
            onClicked: mix.shell.invoke("group.toggle_suspend", groupControls.sel)
        }
        SButton {
            objectName: "groupMode"
            text: groupControls.group >= 0 && mix.mixer.groupSummaries[groupControls.group].indexOf("Absolute") >= 0
                  ? "Absolute" : "Relative"
            implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.mixer.setGroupRelative(groupControls.sel, text === "Absolute")
        }
        SButton {
            objectName: "groupDissolve"
            text: "Ungroup"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.shell.invoke("group.dissolve", groupControls.sel)
        }
    }
    // The views: which sections of a strip are drawn (MixModel, ui-design.md
    // "Mixer strip anatomy"). A collapsed section gives its height to the fader.
    Row {
        id: viewControls
        objectName: "viewControls"
        anchors { right: sendControls.left; rightMargin: Theme.space3; top: parent.top; topMargin: Theme.space1 }
        spacing: 2
        visible: mix.mixer !== null
        width: visible ? implicitWidth : 0
        SButton {
            objectName: "meterPoint"
            text: mix.mixer !== null && mix.mixer.meterPoint === "pre" ? "Pre" : "Post"
            implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.mixer !== null && mix.mixer.meterPoint === "pre"
            onClicked: mix.mixer.meterPoint = mix.mixer.meterPoint === "pre" ? "post" : "pre"
        }
        SButton {
            objectName: "viewIO"
            text: "I/O"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.mixer !== null && mix.mixer.showIO
            onClicked: mix.mixer.showIO = !mix.mixer.showIO
        }
        SButton {
            objectName: "viewInsertsAE"
            text: "Ins A-E"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.mixer !== null && mix.mixer.showInsertsAE
            onClicked: mix.mixer.showInsertsAE = !mix.mixer.showInsertsAE
        }
        SButton {
            objectName: "viewInsertsFJ"
            text: "Ins F-J"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.mixer !== null && mix.mixer.showInsertsFJ
            onClicked: mix.mixer.showInsertsFJ = !mix.mixer.showInsertsFJ
        }
        SButton {
            id: stripsButton
            objectName: "stripsButton"
            text: "Strips"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            implicitWidth: 50 + (mix.hiddenCount > 0 ? 18 : 0)
            labelOffset: mix.hiddenCount > 0 ? -9 : 0
            active: stripsPopup.visible
            onClicked: stripsPopup.toggle()
            Rectangle {
                objectName: "hiddenBadge"
                visible: mix.hiddenCount > 0
                anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                width: 14; height: 14; radius: 7
                color: Theme.caution
                Text {
                    anchors.centerIn: parent
                    text: mix.hiddenCount
                    color: Theme.window
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption - 1; weight: Font.DemiBold }
                }
            }
        }
        Item { width: Theme.space2; height: 1 }
        // Of the selected tracks (ADR-0048); a refusal is held.
        SButton {
            objectName: "newVca"
            text: "+ VCA"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.mixer.newVca("")
        }
        SButton {
            objectName: "newFolder"
            text: "Folder"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.mixer.newFolder("")
        }
        SButton {
            objectName: "viewLoudness"
            visible: mix.loudness !== null
            text: "Loudness"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.loudness !== null && mix.loudness.panelOpen
            onClicked: mix.loudness.togglePanel()
        }
    }
    Row {
        id: sendControls
        objectName: "sendControls"
        // Not anchored to `compensation`: its width would be bound to its
        // own visibility (a binding loop); the margin is its room.
        anchors { right: parent.right; top: parent.top; topMargin: Theme.space1
                  rightMargin: Theme.space4 + (compensation.visible ? compensation.implicitWidth + Theme.space3 : 0) }
        spacing: 2
        visible: mix.sends !== null
        width: visible ? implicitWidth : 0
        // The sends' own switch: A-E or F-J, and a click on the one in use
        // collapses the sends.
        SButton {
            objectName: "sendBankAE"
            text: "Sends A-E"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.sends !== null && mix.sends.bank === 0 && (mix.mixer === null || mix.mixer.showSends)
            onClicked: mix.pickSends(0)
        }
        SButton {
            objectName: "sendBankFJ"
            text: "Sends F-J"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            active: mix.sends !== null && mix.sends.bank === 5 && (mix.mixer === null || mix.mixer.showSends)
            onClicked: mix.pickSends(5)
        }
        Item { width: Theme.space2; height: 1 }
        SButton {
            objectName: "newBus"
            text: "+ Bus"; implicitHeight: 20; fontPx: Theme.textCaption; bold: false
            onClicked: mix.sends.newBus()
        }
    }
    Text {
        id: compensation
        objectName: "compensation"
        anchors { right: parent.right; top: parent.top; margins: Theme.space3; rightMargin: Theme.space4 }
        visible: mix.inserts !== null
        text: mix.inserts !== null ? mix.inserts.compensationText : ""
        color: mix.inserts !== null && mix.inserts.compensationShort ? Theme.alarm : Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 }
               weight: mix.inserts !== null && mix.inserts.compensationShort ? Font.DemiBold : Font.Normal }
    }

    // Fixed widths, never the window divided by the count: past what fits
    // the strips scroll sideways and the master stays where it is
    // (ui-design.md, "Mixer strip anatomy"). Regular until the Mix window's
    // View menu (ui.mixer.views) chooses another.
    property int stripWidth: Theme.stripRegular
    // The least height a strip is laid out in; a shorter window scrolls.
    readonly property real stripMinHeight: 520

    Flickable {
        id: strips
        objectName: "mixStrips"
        anchors {
            left: mixGroups.right; right: vBar.visible ? vBar.left : (loudnessPanel.visible ? loudnessPanel.left : bus.left)
            top: note.bottom; bottom: hBar.top
            leftMargin: Theme.space3; rightMargin: Theme.space3; topMargin: Theme.space2
            bottomMargin: Theme.space1
        }
        clip: true
        contentWidth: (mix.slotCount + mix.auxCount + mix.vcaCount - mix.hiddenSlots.length) * mix.stripWidth
        // A window shorter than a strip needs scrolls up and down; the
        // strips are never squeezed below what their sections can use.
        contentHeight: Math.max(height, mix.stripMinHeight)
        // Not dragged with the left button: a drag on a fader, a pan or an
        // insert slot is that control's, and a flick would take it from it.
        interactive: false
        flickableDirection: Flickable.HorizontalAndVerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        readonly property real stripWidth: mix.stripWidth

        function scrollBy(dx, dy) {
            strips.contentX = Math.max(0, Math.min(Math.max(0, strips.contentWidth - strips.width), strips.contentX + dx))
            strips.contentY = Math.max(0, Math.min(Math.max(0, strips.contentHeight - strips.height), strips.contentY + dy))
        }
        // True where the pointer is over something that takes the wheel
        // itself (a fader, a pan, a button, a field): the wheel then changes
        // that control and never moves the strips.
        function overControl(p) {
            let it = strips.contentItem
            let x = p.x, y = p.y
            for (let n = 0; n < 32; ++n) {
                const c = it.childAt(x, y)
                if (c === null) return false
                if (c.acceptedButtons !== undefined || c.cursorPosition !== undefined) return true
                const q = it.mapToItem(c, x, y)
                it = c; x = q.x; y = q.y
            }
            return false
        }

        // The wheel moves the strips sideways as a mixer's does, Shift too;
        // Ctrl (or a plain wheel when only the height overflows) moves them
        // up and down. A touchpad's pixel deltas are used as they come.
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                if (strips.overControl(Qt.point(e.x, e.y))) return
                const px = e.pixelDelta
                const hasPx = px.x !== 0 || px.y !== 0
                let dx = hasPx ? -px.x : -e.angleDelta.x
                let dy = hasPx ? -px.y : -e.angleDelta.y
                const wide = strips.contentWidth > strips.width + 0.5
                const tall = strips.contentHeight > strips.height + 0.5
                if (dx === 0 && dy !== 0) {
                    const vertical = (e.modifiers & Qt.ControlModifier) !== 0 || (tall && !wide)
                    if (!vertical) { dx = dy; dy = 0 }
                }
                strips.scrollBy(dx, dy)
            }
        }
        // Middle button: press and drag to pan the view.
        DragHandler {
            acceptedButtons: Qt.MiddleButton
            target: null
            property real startX: 0
            property real startY: 0
            onActiveChanged: { startX = strips.contentX; startY = strips.contentY }
            onTranslationChanged: if (active) strips.scrollBy(startX - translation.x - strips.contentX,
                                                              startY - translation.y - strips.contentY)
        }

        Repeater {
            id: stripRepeater
            model: mix.session.trackNames
            ChannelStrip {
                required property int index
                required property string modelData
                readonly property int slot: mix.slotOf(index)
                visible: slot >= 0 && !mix.isHidden("t" + index)
                x: mix.column(slot) * strips.stripWidth
                width: strips.stripWidth - 2
                height: strips.contentHeight
                onGroupClicked: (g) => mix.groupClicked(g)
                onGroupMenuRequested: (g, at) => mix.groupMenuRequested(g, at)
                channels: mix.session.trackChannels(index)
                shell: mix.shell
                session: mix.session
                inserts: mix.inserts
                sends: mix.sends
                io: mix.io
                onInputPickRequested: (at, r) => inputPickerHost.item.open(at, r)
                mixer: mix.mixer
                dragHost: dragLayer
                track: index
                name: modelData
                gainDb: mix.session.gains[index] || 0
                pan: mix.session.pans[index] || 0
                selected: mix.session.selectedTracks.indexOf(index) >= 0
                onNameDragged: (x) => mix.dropBefore = mix.dropStrip(x)
                onNameDropped: {
                    if (mix.dropBefore >= 0) mix.session.dropTracks(index, mix.dropBefore)
                    mix.dropBefore = -1
                }
            }
        }
        // The drop line of a name drag, between the strips.
        Rectangle {
            objectName: "stripDropLine"
            z: 6
            visible: mix.dropBefore >= 0
            width: 2; height: strips.height
            color: Theme.accent
            x: mix.dropX(mix.dropBefore) - 2
        }
        // Buses and returns sit to the right of the tracks behind a divider.
        Rectangle {
            objectName: "auxDivider"
            visible: mix.slotCount > 0 && mix.column(mix.slotCount + mix.auxCount) > mix.column(mix.slotCount)
            x: mix.column(mix.slotCount) * strips.stripWidth - 2
            width: 2
            height: strips.height
            color: Theme.borderStrong
        }
        Repeater {
            id: auxRepeater
            model: mix.sends !== null ? mix.sends.auxes : []
            AuxStrip {
                required property int index
                required property var modelData
                visible: !mix.isHidden("a" + index)
                x: mix.column(mix.slotCount + index) * strips.stripWidth
                width: strips.stripWidth - 2
                height: strips.contentHeight
                shell: mix.shell
                session: mix.session
                sends: mix.sends
                mixer: mix.mixer
                inserts: mix.inserts
                dragHost: dragLayer
                bus: index
                info: modelData
            }
        }
        Repeater {
            model: mix.mixer !== null ? mix.mixer.folderCards : []
            FolderCard {
                required property var modelData
                x: mix.column(modelData.slot) * strips.stripWidth
                width: strips.stripWidth - 2
                height: strips.contentHeight
                mixer: mix.mixer
                info: modelData
            }
        }
        Repeater {
            model: mix.vcaList
            VcaStrip {
                required property int index
                required property var modelData
                vcaIndex: index
                faderTop: bus.faderZone.y
                visible: !mix.isHidden("v" + index)
                x: mix.column(mix.slotCount + mix.auxCount + index) * strips.stripWidth
                width: strips.stripWidth - 2
                height: strips.contentHeight
                shell: mix.shell
                session: mix.session
                mixer: mix.mixer
                info: modelData
            }
        }
    }

    // The bars sit outside the strips, so a strip's controls never lie under
    // them. Dragging a thumb, or a click on its track, moves the strips. The
    // sideways bar's row is always reserved, so the strips' height does not
    // change when it appears.
    StripScrollBar {
        id: hBar
        flick: strips
        anchors { left: mixGroups.right; right: strips.right; bottom: parent.bottom
                  leftMargin: Theme.space3; bottomMargin: Theme.space1 }
        height: 12
    }
    StripScrollBar {
        id: vBar
        flick: strips
        vertical: true
        anchors { right: loudnessPanel.visible ? loudnessPanel.left : bus.left; top: strips.top; bottom: strips.bottom
                  rightMargin: Theme.space1 }
        width: 12
    }

    // Beside the master: its loudness against a target.
    // Not made at all where the loudness is not wired: the panel reads its
    // model in every binding, shown or not.
    Loader {
        id: loudnessPanel
        anchors { right: bus.left; top: note.bottom; bottom: parent.bottom
                  rightMargin: Theme.space2; topMargin: Theme.space2; bottomMargin: Theme.space3 }
        width: 176
        active: mix.loudness !== null
        visible: active && mix.loudness.panelOpen
        sourceComponent: LoudnessPanel {
            objectName: "loudnessPanel"
            shell: mix.shell
            loudness: mix.loudness
        }
    }

    ChannelStrip {
        id: bus
        anchors { right: parent.right; top: note.bottom; bottom: parent.bottom
                  rightMargin: Theme.space3; topMargin: Theme.space2; bottomMargin: Theme.space3 }
        width: Theme.stripWide
        shell: mix.shell
        session: mix.session
        inserts: mix.inserts
        sends: mix.sends
        io: mix.io
        mixer: mix.mixer
        dragHost: dragLayer
        track: -1
        name: "Master"
        hasPan: false
        gainDb: mix.session.busGain
    }

    // --- dragging an insert between slots and strips -------------------------
    Item {
        id: dragLayer
        objectName: "insertDragLayer"
        anchors.fill: parent
        z: 20
        property bool dragging: false
        property bool copying: false
        property int fromTrack: -1
        property int fromSlot: -1
        property int targetTrack: -1
        property int targetSlot: -1
        property string name
        property real gx: 0
        property real gy: 0

        function beginDrag(track, slot, name) {
            hint.visible = false
            fromTrack = track; fromSlot = slot; dragLayer.name = name
            targetTrack = -1; targetSlot = -1
            dragging = true
        }
        function slotIn(st, x, y) {
            if (st === null || !st.visible) return -1
            const f = dragLayer.mapToItem(st.insertFrame, x, y)
            if (f.x < 0 || f.y < 0 || f.x >= st.insertFrame.width || f.y >= st.insertFrame.height) return -1
            const col = st.insertColumn
            const p = dragLayer.mapToItem(col, x, y)
            if (p.x < 0 || p.y < 0 || p.x >= col.width || p.y >= col.height) return -1
            const c = col.childAt(p.x, p.y)
            return c !== null && c.slot !== undefined ? c.slot : -1
        }
        function slotUnder(x, y) {
            // The Master's slots, outside the scrolling strips (ADR-0244).
            const m = slotIn(bus, x, y)
            if (m >= 0) return { track: bus.insertStrip, slot: m }
            // Strips scrolled out of view, and slots scrolled out of their
            // frame, are not drop targets: the pointer is over something else.
            const v = dragLayer.mapToItem(strips, x, y)
            if (v.x < 0 || v.y < 0 || v.x >= strips.width || v.y >= strips.height)
                return { track: -1, slot: -1 }
            for (let i = 0; i < stripRepeater.count; ++i) {
                const s = slotIn(stripRepeater.itemAt(i), x, y)
                if (s >= 0) return { track: i, slot: s }
            }
            // The returns' rows follow the tracks' in InsertModel::strips.
            for (let a = 0; a < auxRepeater.count; ++a) {
                const st = auxRepeater.itemAt(a)
                const s = slotIn(st, x, y)
                if (s >= 0) return { track: st.strip, slot: s }
            }
            return { track: -1, slot: -1 }
        }
        function dragTo(x, y, alt) {
            gx = x; gy = y; copying = alt
            const t = slotUnder(x, y)
            targetTrack = t.track; targetSlot = t.slot
        }
        function endDrag(alt) {
            const ft = fromTrack, fs = fromSlot, tt = targetTrack, ts = targetSlot
            dragging = false
            fromTrack = fromSlot = targetTrack = targetSlot = -1
            if (tt >= 0 && mix.inserts !== null) mix.inserts.dropInsert(ft, fs, tt, ts, alt)
        }
        function cancelDrag() {
            dragging = false
            fromTrack = fromSlot = targetTrack = targetSlot = -1
        }
        function openMenu(track, slot, x, y) {
            hint.visible = false
            slotMenu.show(track, slot, x, y)
        }
        function showHint(track, slot, text, x, y, alarm) {
            if (dragging) return
            hint.track = track; hint.slot = slot
            hint.text = text; hint.alarm = alarm
            hint.x = Math.max(Theme.space1, Math.min(x, mix.width - hint.width - Theme.space1))
            hint.y = y + 2
            hint.visible = true
        }
        function hideHint(track, slot) {
            if (hint.track === track && hint.slot === slot) hint.visible = false
        }

        Rectangle {
            id: hint
            objectName: "insertHint"
            property int track: -1
            property int slot: -1
            property string text
            property bool alarm: false
            visible: false
            width: Math.min(280, hintText.implicitWidth + 2 * Theme.space2)
            height: hintText.implicitHeight + 2 * Theme.space1
            radius: Theme.radiusSmall
            color: hint.alarm ? Theme.alarmSurface : Theme.panel
            border.color: hint.alarm ? Theme.alarm : Theme.borderStrong
            Text {
                id: hintText
                x: Theme.space2; y: Theme.space1
                width: Math.min(implicitWidth, 280 - 2 * Theme.space2)
                wrapMode: Text.Wrap
                text: hint.text
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }

        Rectangle {
            objectName: "insertDragGhost"
            visible: dragLayer.dragging
            x: dragLayer.gx + Theme.space2
            y: dragLayer.gy + Theme.space1
            width: ghostText.implicitWidth + 2 * Theme.space2
            height: Theme.insertSlotHeight + Theme.space1
            radius: Theme.radiusSmall
            color: Theme.raised
            border.color: Theme.accent
            opacity: 0.92
            Text {
                id: ghostText
                anchors.centerIn: parent
                text: (dragLayer.copying ? "Copy " : "Move ") + dragLayer.name
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
            }
        }
    }

    // --- the Strips menu: every strip listed, hidden or not (ADR-0130) ----
    MouseArea {
        anchors.fill: parent
        visible: stripsPopup.visible
        z: 27
        onClicked: stripsPopup.visible = false
    }
    Rectangle {
        id: stripsPopup
        objectName: "stripsPopup"
        visible: false
        z: 28
        width: 200
        height: Math.min(mix.height - 40, popupColumn.implicitHeight + 2 * Theme.space1)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        function toggle() {
            const p = stripsButton.mapToItem(mix, 0, stripsButton.height)
            x = Math.max(Theme.space2, Math.min(p.x, mix.width - width - Theme.space2))
            y = p.y + 2
            visible = !visible
        }
        readonly property var rows: {
            const out = []
            const names = mix.session.trackNames
            for (let i = 0; i < names.length; ++i) out.push({ key: "t" + i, label: names[i], kind: "t" })
            const aux = mix.sends !== null ? mix.sends.auxes : []
            for (let a = 0; a < aux.length; ++a) {
                if (aux[a].implicit !== true) out.push({ key: "a" + a, label: aux[a].name, kind: "a" })
            }
            for (let v = 0; v < mix.vcaList.length; ++v) out.push({ key: "v" + v, label: mix.vcaList[v].name, kind: "v" })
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
                            return mine.length > 0 && mine.every(r => mix.isHidden(r.key))
                        }
                        active: allHidden
                        onClicked: mix.setKindHidden(modelData.k, !allHidden)
                    }
                }
                SButton {
                    objectName: "stripsShowAll"
                    width: popupColumn.width; implicitHeight: 22; bold: false; fontPx: Theme.textSmall
                    text: "Show all"
                    available: mix.hiddenCount > 0
                    onClicked: mix.showAll()
                }
                Repeater {
                    model: stripsPopup.rows
                    SButton {
                        required property var modelData
                        objectName: "stripsRow_" + modelData.key
                        width: popupColumn.width; implicitHeight: 22; bold: false; fontPx: Theme.textSmall
                        alignLeft: true
                        text: (mix.isHidden(modelData.key) ? "Hidden  " : "Shown   ") + modelData.label
                        active: mix.isHidden(modelData.key)
                        activeColour: Theme.caution
                        onClicked: mix.setStripHidden(modelData.key, !mix.isHidden(modelData.key))
                    }
                }
                Text {
                    text: "Master is always shown"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
        }
    }

    // --- the slot menu: right-click on a slot ---------------------------------
    MouseArea {
        anchors.fill: parent
        visible: slotMenu.visible
        z: 29
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: slotMenu.visible = false
    }
    Rectangle {
        id: slotMenu
        objectName: "insertMenu"
        property int track: -1
        property int slot: -1
        readonly property var info: mix.inserts !== null && track >= 0 && track < mix.inserts.strips.length
                                    ? mix.inserts.strips[track].slots[slot] : ({ present: false })
        function show(t, s, x, y) {
            track = t; slot = s
            if (!info.present) {
                mix.inserts.openBrowser(t, s)
                return
            }
            slotMenu.x = Math.min(x, mix.width - width - Theme.space2)
            slotMenu.y = Math.min(y, mix.height - height - Theme.space2)
            visible = true
        }
        visible: false
        z: 30
        width: 172
        height: menuColumn.implicitHeight + 2 * Theme.space1
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong

        Column {
            id: menuColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space1 }
            spacing: 2
            Repeater {
                model: [
                    { label: "Parameters", act: "panel", show: true },
                    { label: slotMenu.info.bypass ? "Bypass off" : "Bypass", act: "bypass", show: true },
                    { label: slotMenu.info.active ? "Make inactive" : "Make active", act: "active", show: true },
                    { label: "Retry the chain", act: "retry", show: slotMenu.info.faulted === true },
                    { label: "Replace plugin", act: "replace", show: true },
                    { label: "Remove", act: "remove", show: true }
                ]
                SButton {
                    required property var modelData
                    visible: modelData.show
                    width: menuColumn.width
                    implicitHeight: 22
                    bold: false
                    fontPx: Theme.textSmall
                    text: modelData.label
                    available: modelData.act !== "retry" || mix.shell.implemented("plugin.retry")
                    onClicked: {
                        const t = slotMenu.track, s = slotMenu.slot
                        slotMenu.visible = false
                        switch (modelData.act) {
                        case "panel": mix.inserts.openPanel(t, s); break
                        case "bypass": mix.inserts.toggleBypass(t, s); break
                        case "active": mix.inserts.setActive(t, s, !slotMenu.info.active); break
                        case "retry": mix.shell.invoke("plugin.retry", t); break
                        case "replace": mix.inserts.openBrowser(t, s); break
                        case "remove": mix.inserts.remove(t, s); break
                        }
                    }
                }
            }
        }
    }

    // --- the bus chooser and the send window ---------------------------------
    SendChooser {
        objectName: "sendChooser"
        anchors.fill: parent
        z: 41
        visible: mix.sends !== null && mix.sends.chooserOpen
        sends: mix.sends
    }
    SendWindow {
        objectName: "sendWindow"
        // Beside the master and the loudness panel, never under them, and
        // inside the window whatever its size.
        x: Math.max(Theme.space2, Math.min(parent.width - width - Theme.space2,
               (loudnessPanel.visible ? loudnessPanel.x : bus.x) - width - Theme.space2))
        y: Math.max(Theme.space2, Math.min(parent.height - height - Theme.space2, Theme.space6))
        z: 36
        visible: mix.sends !== null && mix.sends.windowOpen
        shell: mix.shell
        session: mix.session
        sends: mix.sends
    }

    // --- the plugin chooser and the parameter panel --------------------------
    PluginBrowser {
        objectName: "pluginBrowser"
        anchors.fill: parent
        z: 40
        visible: mix.inserts !== null && mix.inserts.browserOpen
        shell: mix.shell
        inserts: mix.inserts
    }
    InsertPanel {
        objectName: "insertPanel"
        anchors.fill: parent
        z: 35
        visible: mix.inserts !== null && mix.inserts.panelOpen
        shell: mix.shell
        inserts: mix.inserts
    }
    // The inputs an audio track records from, under a strip's input button.
    Loader {
        id: inputPickerHost
        objectName: "mixInputPickerHost"
        anchors.fill: parent
        z: 45
        active: mix.io !== null
        sourceComponent: InputPicker { io: mix.io; notice: true }
    }
}
