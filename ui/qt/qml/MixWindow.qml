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
    property var pitchPanel: null   // the Pitch editor's controller, or null
    property SendModel sends: null
    property IoSetupModel io: null
    // An overlay of the shell (a floating window, a dialog, a menu) is open
    // over this window; set by Main.
    property bool externalOverlay: false
    // Any window or menu open over the strips, the shell's or this window's
    // own (the plug-in chooser, a panel, a menu): the wheel then moves no
    // fader, pan or strip, and what is open keeps it.
    readonly property bool overlayOpen: externalOverlay || ownOverlays.open
    property MixModel mixer: null
    // The master's loudness (LoudnessModel); null where it is not wired.
    property LoudnessModel loudness: null
    // The click's strip (ClickModel) and the transport's click switch; the
    // strip is not made where the model is not wired.
    property ClickModel clickModel: null
    property bool clickOn: false
    // A group chip on a strip: select its members, or open its menu.
    signal groupClicked(int group)
    // "Tone Match..." in a track's insert menu (ADR-0309): the display track.
    signal toneMatchRequested(int track)
    // "Mix Balance..." in the group controls (ADR-0315).
    signal mixBalanceRequested()
    signal masterAssistantRequested()
    // The loudness screen's "AS Loudness...": the monitor window on the master.
    signal loudnessMonitorRequested()
    signal vocalGlueRequested(int track)
    signal guitarRebuildRequested(int strip)
    signal guitarLayerRequested(int strip)
    // "Note Map..." of AS Root (ADR-0413): its panel and its slot's menu.
    property var rootMap: null
    property var drumKits: null
    signal rootMapRequested(int track, int slot)
    property bool drumKitAvailable: false
    signal drumKitRequested(int track, int slot)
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
    // One flag per track, from the view model; re-read when it announces them.
    // An armed track is drawn whatever was hidden, as its Edit row is.
    readonly property var trackHidden: {
        const out = []
        if (views === null) return out
        for (const r of views.rows) out.push(r.hidden === true && r.armed !== true)
        return out
    }
    // A bus an Out pick made (ADR-0273) has no strip: it is the device
    // output, not a bus the operator made, so its card is never drawn.
    function isImplicitAux(i) {
        return sends !== null && i < sends.auxes.length && sends.auxes[i].implicit === true
    }
    function isHidden(key) {
        if (key[0] === "t") return trackHidden[parseInt(key.substring(1))] === true
        if (hiddenIds[key] === true) return true
        const i = parseInt(key.substring(1))
        return key[0] === "a" && (isImplicitAux(i) || groupHidden.indexOf(i) >= 0)
    }
    // Buses a group's eye hid, in either window.
    readonly property var groupHidden: {
        session.groupList
        return Array.from(session.groupHiddenBuses)
    }
    // A track key goes to the view model (a refusal, an armed track, is held
    // there); a bus or VCA key is this window's own.
    function setStripHidden(key, hidden) {
        if (!/^[tav][0-9]+$/.test(key) || isHidden(key) === hidden) return
        if (key[0] === "t") {
            if (views !== null) views.setHiddenHeld(parseInt(key.substring(1)), hidden)
            return
        }
        if (key[0] === "a" && !hidden) session.setBusesHidden([parseInt(key.substring(1))], false)
        const h = Object.assign({}, hiddenIds)
        if (hidden) h[key] = true; else delete h[key]
        hiddenIds = h
    }
    function setKindHidden(kind, hidden) {
        const n = kind === "t" ? session.trackCount : kind === "a" ? auxCount : vcaCount
        for (let i = 0; i < n; ++i) setStripHidden(kind + i, hidden)
    }
    function showAllLocal() {
        hiddenIds = ({})
        session.showAllBuses()
    }
    function showAll() {
        showAllLocal()
        if (views !== null && views.hiddenCount > 0) views.showAllHeld()
    }
    // A strip name dragged to `x` along the strips lands before the first
    // shown track strip whose middle is right of it, or after the last.
    property int dropBefore: -1
    function stripShown(i) { return slotOf(i) >= 0 && !isHidden("t" + i) }
    function dropStrip(x) {
        // Grouped by bus, the places are not the tracks' order: no reorder.
        if (groupByOutput) return -1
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
            if ((isImplicitAux(a) || groupHidden.indexOf(a) >= 0) && hiddenIds["a" + a] !== true)
                out.push(slotCount + a)
        }
        return out
    }
    readonly property int hiddenCount: Object.keys(hiddenIds).length + trackHidden.filter(h => h).length
        + groupHidden.filter(a => hiddenIds["a" + a] !== true).length
    // The column of the card at `slot`: the hidden cards before it close up.
    function column(slot) { return order.column(slot) }
    // Strips drawn beside the bus they feed (MixViewBar, MixOrder).
    property bool groupByOutput: false
    property bool wideStrips: false
    MixOrder { id: order; mix: mix }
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
        anchors { left: mixGroups.right; right: parent.right; top: parent.top; margins: Theme.space3; leftMargin: Theme.space4
                  rightMargin: parent.width - toolbar.leftEdge + Theme.space3 }
        elide: Text.ElideRight
        text: (mix.inserts !== null && mix.inserts.pluginsDisabled
               ? "This engine hosts no plugins yet: inserts are kept with the session and do not run. "
               : "")
              + (mix.mixer !== null ? mix.mixer.note : "Mix state is kept with the session.")
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    MixToolbar {
        id: toolbar
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: rowBottom
        mix: mix
        stripsPopup: stripsPopup
    }

    // Fixed widths, never the window divided by the count: past what fits
    // the strips scroll sideways and the master stays where it is
    // (ui-design.md, "Mixer strip anatomy"). Regular, or Expanded from the
    // view bar so that long plug-in names are read.
    property int stripWidth: wideStrips ? Theme.stripExpanded : Theme.stripRegular
    // The least height a strip is laid out in; a shorter window scrolls.
    readonly property real stripMinHeight: 520

    // Middle button: press and drag anywhere over the strips and they follow
    // the hand, sideways and, in a window shorter than a strip, up and down.
    MiddleDragPan {
        objectName: "mixPanLayer"
        anchors.fill: strips
        z: 5
        onMoved: (dx, dy) => strips.scrollBy(-dx, -dy)
    }

    Flickable {
        id: strips
        objectName: "mixStrips"
        anchors {
            left: mixGroups.right; right: vBar.visible ? vBar.left : (loudnessPanel.visible ? loudnessPanel.left : clickHost.left)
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
        StripsWheel { flick: strips }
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
            visible: !mix.groupByOutput && mix.slotCount > 0 && mix.column(mix.slotCount + mix.auxCount) > mix.column(mix.slotCount)
            x: mix.column(mix.slotCount) * strips.stripWidth - 2
            width: 2
            height: strips.height
            color: Theme.borderStrong
        }
        Repeater {
            id: auxRepeater
            // A count, not the list: a ride changes the list on every step,
            // and a list model rebuilds every strip, so the fader under the
            // hand was destroyed after its first step and the drag ended.
            model: mix.sends !== null ? mix.sends.auxes.length : 0
            AuxStrip {
                required property int index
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
                onGroupClicked: (g) => mix.groupClicked(g)
                onGroupMenuRequested: (g, at) => mix.groupMenuRequested(g, at)
                info: index < mix.sends.auxes.length ? mix.sends.auxes[index]
                                                     : ({ name: "", gainDb: 0, gainText: "0.0", pan: 0, panText: "C", mute: false })
            }
        }
        MixVcaStrips {
            mix: mix
            stripWidth: strips.stripWidth
            stripHeight: strips.contentHeight
            faderTop: bus.faderZone.y
        }
    }

    // The bars sit outside the strips, so a strip's controls never lie under
    // them. Dragging a thumb, or a click on its track, moves the strips. The
    // sideways bar's row is always reserved, so the strips' height does not
    // change when it appears.
    MixViewBar {
        id: viewBar
        mix: mix
        anchors { left: mixGroups.right; bottom: parent.bottom; leftMargin: Theme.space3 }
    }
    StripScrollBar {
        id: hBar
        flick: strips
        anchors { left: viewBar.right; right: strips.right; bottom: parent.bottom
                  leftMargin: Theme.space3; bottomMargin: Theme.space1 }
        height: 12
    }
    StripScrollBar {
        id: vBar
        flick: strips
        vertical: true
        anchors { right: loudnessPanel.visible ? loudnessPanel.left : clickHost.left; top: strips.top; bottom: strips.bottom
                  rightMargin: Theme.space1 }
        width: 12
    }

    // Beside the master: its loudness against a target.
    // Not made at all where the loudness is not wired: the panel reads its
    // model in every binding, shown or not.
    Loader {
        id: loudnessPanel
        anchors { right: clickHost.left; top: note.bottom; bottom: parent.bottom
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

    // The loudness meter screen, over the strips, opened from the panel.
    Loader {
        id: loudnessScreen
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 980)
        height: Math.min(parent.height - 2 * Theme.space4, 620)
        z: 20
        active: mix.loudness !== null
        visible: active && mix.loudness.screenOpen
        sourceComponent: LoudnessScreen {
            objectName: "loudnessScreen"
            loudness: mix.loudness
            onMonitorRequested: mix.loudnessMonitorRequested()
        }
    }

    // The click's strip beside the Master: open while the click is on, a
    // narrow tab saying it is off otherwise. No width where it is not wired.
    // A small gap to the Master: the strips already keep their own margin, and
    // 18 strips must still fit a 1920 px window with the 22 px tab (mix layout test).
    Item {
        id: clickHost
        objectName: "clickHost"
        anchors { right: bus.left; top: note.bottom; bottom: parent.bottom
                  rightMargin: Theme.space1; topMargin: Theme.space2; bottomMargin: Theme.space3 }
        width: clickLoader.active ? clickLoader.width : 0
        Loader {
            id: clickLoader
            anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
            active: mix.clickModel !== null && mix.clickModel.available
            width: item !== null ? item.width : 0
            sourceComponent: ClickStrip {
                shell: mix.shell
                click: mix.clickModel
                clickOn: mix.clickOn
                openWidth: mix.stripWidth
            }
        }
    }
    Loader {
        id: clickChooser
        anchors.fill: parent
        z: 20
        active: mix.clickModel !== null
        visible: active && mix.clickModel.chooserOpen
        sourceComponent: ClickChooser { click: mix.clickModel }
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
    InsertDragLayer {
        id: dragLayer
        anchors.fill: parent
        z: 20
        mix: mix
        bus: bus
        strips: strips
        stripRepeater: stripRepeater
        auxRepeater: auxRepeater
        slotMenu: slotMenu
    }

    // --- the Strips menu: every strip listed, hidden or not (ADR-0130) ----
    MouseArea {
        anchors.fill: parent
        visible: stripsPopup.visible
        z: 27
        onClicked: stripsPopup.visible = false
    }
    StripsPopup {
        id: stripsPopup
        host: mix
        opener: toolbar.stripsButton
    }

    // --- the slot menu: right-click on a slot ---------------------------------
    MouseArea {
        anchors.fill: parent
        visible: slotMenu.visible
        z: 29
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: slotMenu.visible = false
    }
    InsertSlotMenu {
        id: slotMenu
        mix: mix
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
        // Under the window's own row of buttons, which stays in reach (the
        // panel used to lie over its right end).
        anchors { fill: parent; topMargin: toolbar.rowBottom }
        z: 35
        // A menu or dialog over the window: no wheel turn changes a value.
        externalOverlay: mix.externalOverlay
        visible: mix.inserts !== null && mix.inserts.panelOpen
        shell: mix.shell
        inserts: mix.inserts
        rootMap: mix.rootMap
        onRootMapRequested: (track, slot) => mix.rootMapRequested(track, slot)
        drumKitAvailable: mix.drumKitAvailable
        onDrumKitRequested: (track, slot) => mix.drumKitRequested(track, slot)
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

    // --- the wheel stops here while anything is open over the strips ----------
    OverlayWatch { id: ownOverlays; scope: mix; minZ: 25 }
    WheelShield { objectName: "mixWheelShield"; anchors.fill: parent; z: 24; active: mix.overlayOpen }
}
