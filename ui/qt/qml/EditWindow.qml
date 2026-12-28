// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window: rulers, track headers, and the timeline.
// The timeline and rulers are scene-graph items (Sonora.Timeline,
// Sonora.Ruler); the headers are ordinary controls, which is what they are.
// Every gesture goes to SessionModel, and every button sends the command its
// key sends; a solo button's modifier clicks (Ctrl: solo safe, Alt: every
// track) are MixModel's, the same as on a Mix window strip.
import QtQuick
import Sonora

Item {
    id: edit
    required property ShellModel shell
    required property SessionModel session
    // The solo button's modifier clicks; null where they are not wired.
    property MixModel mixer: null
    // The inputs the audio tracks record from (IoSetupModel); null where it
    // is not wired, which draws no input buttons.
    property IoSetupModel io: null
    // An overlay of the shell is open over this window; set by Main.
    property bool externalOverlay: false
    // Any window or menu open over the tracks, the shell's or this window's
    // own: the wheel then scrolls and zooms nothing under it.
    readonly property bool overlayOpen: externalOverlay || ownOverlays.open
    // Where each track's fader feeds (SendModel); null draws no Out buttons.
    property SendModel sends: null
    property InsertModel inserts: null
    // The Pitch editor's controller; null where the build has none.
    property var pitchPanel: null
    function showPitchMenu(track, from, x, y) {
        const p = edit.mapFromItem(from, x, y)
        pitchMenu.showInsert(track, p.x, p.y)
    }
    // The Header chips of the track list (TrackViewModel): bits 1 I/O, 2 Inserts,
    // 4 Sends, 8 Fader; I/O alone where the model is not wired.
    readonly property int headerViews: typeof trackViews !== "undefined" && trackViews !== null
                                       ? trackViews.headerViews : 1
    // The TrackViewModel itself, for the track heights; null where it is not wired.
    readonly property var trackViewModel: typeof trackViews !== "undefined" ? trackViews : null
    // Ruler scale for the roll drag. SessionModel does not expose the view's
    // frames-per-pixel yet, so this is the area's default, not the zoom.
    property real rollPixelsPerSecond: 100
    // The transport's loop and punch ranges, drawn on the rulers; null where
    // the transport is not wired, which draws neither band.
    property var transport: null
    // The shell sets `rollDrag` as a context property; a host without it (a
    // test view) gets null, and the ruler's Option-drag is then inert.
    readonly property var rollMaths: typeof rollDrag !== "undefined" ? rollDrag : null
    // A track header was right-clicked: the window draws the Track menu there.
    signal trackMenuRequested(real x, real y, int track)
    // A track's playlist selector was clicked: the window draws its menu.
    signal playlistMenuRequested(int track, real x, real y)
    // A group chip in a track header: select its members, or open its menu.
    signal groupClicked(int group)
    signal groupMenuRequested(int group, Item at)
    // A row of the clip's right-click menu: run as the Edit menu's is.
    signal clipCommandChosen(string command)

    // A track's top in the track area, before the scroll: its lanes, when
    // disclosed, make the rows below it start lower.
    function rowTop(index) {
        const r = session.trackRows[index]
        return r !== undefined ? r.top : index * session.trackHeight
    }
    // The row a name dragged to content height `y` lands before: the first
    // shown row whose middle is below it, or the track count (the bottom).
    function dropRow(y) {
        const n = session.trackCount
        for (let i = 0; i < n; ++i) {
            const r = session.trackRows[i] || ({})
            if (r.hidden === true) continue
            const h = r.height !== undefined ? r.height : session.trackHeight
            if (y < rowTop(i) + h / 2) return i
        }
        return n
    }
    function rowBottom(index) {
        const r = session.trackRows[index] || ({})
        return rowTop(index) + (r.height !== undefined ? r.height : session.trackHeight)
    }
    // Where a name drag would drop, -1 when none is under way.
    property int dropBefore: -1

    // --- rulers ---------------------------------------------------------------
    EditRulers {
        id: rulers
        anchors { left: parent.left; right: parent.right; top: parent.top }
        edit: edit
    }

    // --- Sample Edit panel (ADR-0096) ------------------------------------------
    SampleEditBar {
        id: samplePanel
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        edit: edit
    }

    // --- tracks ---------------------------------------------------------------
    Item {
        id: tracks
        anchors { left: parent.left; right: parent.right; top: rulers.bottom
                  bottom: hBar.visible ? hBar.top : samplePanel.top }
        clip: true

        // A new session starts with no tracks (session.empty_default); say
        // how to make one instead of showing a blank pane.
        Text {
            objectName: "editEmptyState"
            anchors.centerIn: parent
            z: 2
            visible: edit.session.trackNames.length === 0
            text: "No tracks — Track > New… (Ctrl+Shift+N)"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }

        // Headers scroll with the lanes, by the same offset.
        Item {
            id: headers
            width: Theme.trackHeaderWidth
            height: parent.height
            clip: true
            // The drop line of a name drag, over the rows.
            Rectangle {
                objectName: "trackDropLine"
                z: 200
                visible: edit.dropBefore >= 0
                width: parent.width; height: 2
                color: Theme.accent
                y: (edit.dropBefore >= edit.session.trackCount
                    ? (edit.session.trackCount > 0 ? edit.rowBottom(edit.session.trackCount - 1) : 0)
                    : edit.rowTop(Math.max(edit.dropBefore, 0))) - edit.session.scrollY - 1
            }
            Repeater {
                model: edit.session.trackNames
                TrackHeader {
                    owner: edit
                    onInputPickRequested: (at, r) => inputPickerHost.item.open(at, r)
                    onHeightMenuRequested: (t, x, y) => {
                        const p = edit.mapFromItem(null, x, y)
                        heightMenu.openAt(t, p.x, p.y)
                    }
                }
            }
        }

        // The automation lanes under a track, one row each; the lane itself
        // is drawn by the timeline, level with this name.
        Item {
            id: laneHeaders
            width: Theme.trackHeaderWidth
            height: parent.height
            clip: true
            Repeater {
                model: edit.session.trackRows
                Item {
                    id: laneBlock
                    required property int index
                    required property var modelData
                    visible: modelData.shown === true
                    y: modelData.top + modelData.height - edit.session.scrollY
                    width: laneHeaders.width
                    height: edit.session.autolaneNames.length * edit.session.autolaneHeight
                    Repeater {
                        model: edit.session.autolaneNames
                        Rectangle {
                            id: laneHeader
                            required property int index
                            required property string modelData
                            // Volume, Pan, Volume Trim: the timeline's colours.
                            readonly property color laneColour: index === 0 ? Theme.automationVolume
                                                              : index === 1 ? Theme.automationPan
                                                              : Theme.automationTrim
                            objectName: "autolaneHeader" + laneBlock.index + "_" + index
                            y: index * edit.session.autolaneHeight
                            width: laneBlock.width
                            height: edit.session.autolaneHeight
                            color: Theme.sunken
                            Rectangle { width: 3; height: parent.height - 2; color: laneHeader.laneColour }
                            Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
                            Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
                            Text {
                                x: Theme.space3; y: Theme.space2
                                text: laneHeader.modelData
                                color: laneHeader.laneColour
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                            }
                            // The lane's vertical scale (ADR-0364): the window of
                            // values it shows; the menu changes it.
                            SButton {
                                id: scaleButton
                                objectName: "autolaneScale" + laneBlock.index + "_" + laneHeader.index
                                anchors { right: parent.right; top: parent.top; rightMargin: Theme.space2; topMargin: Theme.space1 }
                                implicitHeight: 18
                                implicitWidth: 56
                                bold: false
                                fontPx: Theme.textCaption
                                text: (laneBlock.modelData.scales || [])[laneHeader.index] || ""
                                tip: "Vertical scale of this lane"
                                onClicked: {
                                    const p = edit.mapFromItem(laneHeader, 0, height)
                                    laneScaleMenu.openAt(laneBlock.index, laneHeader.index, p.x + width, p.y)
                                }
                            }
                            // Clears the whole lane, whatever is selected (ADR-0372);
                            // Undo brings it back. Dimmed, still clickable, on an
                            // empty lane so the click can say why nothing went.
                            SButton {
                                objectName: "autolaneClear" + laneBlock.index + "_" + laneHeader.index
                                anchors { right: scaleButton.left; top: parent.top; rightMargin: Theme.space1; topMargin: Theme.space1 }
                                implicitHeight: 18
                                implicitWidth: 40
                                bold: false
                                fontPx: Theme.textCaption
                                text: "Clear"
                                available: { laneBlock.modelData; return edit.session.autolaneHasPoints(laneBlock.index, laneHeader.index) }
                                tip: available ? "Clear this lane; Undo brings it back" : "No automation on this lane"
                                onClicked: edit.shell.invokeWith("automation.clear_lane", laneBlock.index, "" + laneHeader.index)
                            }
                            Text {
                                x: Theme.space3; y: Theme.space2 + 16
                                width: parent.width - 2 * Theme.space3
                                elide: Text.ElideRight
                                text: (laneBlock.modelData.captions || [])[laneHeader.index] || ""
                                color: Theme.textTertiary
                                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
                            }
                        }
                    }
                }
            }
        }

        // The take lanes under a track (ADR-0031 §1): one row for each of its
        // other playlists, the name and the button that copies the range
        // selected on the lane to the main playlist. The lane itself is
        // drawn by the timeline, level with this name.
        Item {
            id: takeHeaders
            width: Theme.trackHeaderWidth
            height: parent.height
            clip: true
            Repeater {
                model: edit.session.trackRows
                Item {
                    id: takeBlock
                    required property int index
                    required property var modelData
                    visible: modelData.lanesShown === true
                    y: modelData.top + modelData.height + modelData.lanesTop - edit.session.scrollY
                    width: takeHeaders.width
                    height: (modelData.laneNames || []).length * edit.session.compLaneHeight
                    Repeater {
                        model: takeBlock.modelData.laneNames || []
                        Rectangle {
                            id: takeHeader
                            required property int index
                            required property string modelData
                            readonly property bool ready: edit.session.laneSelection.ready === true &&
                                edit.session.laneSelection.track === takeBlock.index &&
                                edit.session.laneSelection.lane === index
                            objectName: "takeHeader" + takeBlock.index + "_" + index
                            y: index * edit.session.compLaneHeight
                            width: takeBlock.width
                            height: edit.session.compLaneHeight
                            color: Theme.sunken
                            Rectangle { width: 3; height: parent.height - 2; color: Theme.accent }
                            Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
                            Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
                            Text {
                                x: Theme.space3; y: Theme.space2
                                width: parent.width - 2 * Theme.space3 - toMain.width - makeMain.width - 2 * Theme.space1
                                elide: Text.ElideRight
                                text: takeHeader.modelData
                                color: Theme.text
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                            }
                            // Make this lane the track's active playlist; the old
                            // main becomes a lane (ADR-0031 section 1). One undo
                            // step, no range needed. While a take is open the
                            // command refuses and the window holds why.
                            SButton {
                                id: makeMain
                                objectName: "makeMain" + takeBlock.index + "_" + takeHeader.index
                                x: toMain.x - width - Theme.space1
                                y: Theme.space2 - 2
                                implicitWidth: 64; implicitHeight: 18
                                fontPx: Theme.textCaption
                                text: "Make Main"
                                onClicked: edit.shell.invokeWith("track.playlist_choose", takeBlock.index, takeHeader.modelData)
                            }
                            // Pro Tools' Copy Selection to Main Playlist. Dimmed
                            // until a range is selected here; a click then
                            // says what to select.
                            SButton {
                                id: toMain
                                objectName: "toMain" + takeBlock.index + "_" + takeHeader.index
                                x: parent.width - width - Theme.space3 - 8
                                y: Theme.space2 - 2
                                implicitWidth: 52; implicitHeight: 18
                                fontPx: Theme.textCaption
                                text: "To Main"
                                active: takeHeader.ready
                                available: takeHeader.ready
                                onClicked: edit.shell.invoke("comp.copy_to_main", -1)
                            }
                            Text {
                                x: Theme.space3; y: parent.height - height - Theme.space2
                                width: parent.width - 2 * Theme.space3 - 8
                                elide: Text.ElideRight
                                text: edit.session.quickSwipe ? "Quick Swipe: drag to comp"
                                                              : "Drag a range, then To Main"
                                color: Theme.textTertiary
                                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                            }
                        }
                    }
                }
            }
        }

        Timeline {
            id: timeline
            objectName: "timeline"
            x: Theme.trackHeaderWidth
            width: parent.width - Theme.trackHeaderWidth
            height: parent.height
            session: edit.session

            Connections {
                // A key pressed or let go mid-drag: Alt copies, Shift holds the
                // time of a range dragged to another track (ADR-0368).
                target: edit.shell
                function onKeyModifiersChanged(ctrl, alt, shift) {
                    edit.session.setPointerModifiers(ctrl, alt, shift)
                }
            }
            // The Zoomer's box: time only, so the full height of the lanes.
            Rectangle {
                objectName: "zoomBox"
                z: 1
                readonly property real from: Math.max(0, Math.min(lanes.pressX, lanes.mouseX))
                readonly property real to: Math.min(parent.width, Math.max(lanes.pressX, lanes.mouseX))
                visible: lanes.zooming && to - from >= 4
                x: from; width: to - from; height: parent.height
                color: Theme.selectionFill
                border { width: 1; color: Theme.accent }
            }
            // A drag held past the edge keeps scrolling, the pointer still.
            Timer {
                interval: 16; repeat: true
                running: lanes.pressed && lanes.pressedButtons === Qt.LeftButton
                onTriggered: edit.session.edgeScroll(lanes.mouseX, lanes.mouseY)
            }
            MouseArea {
                id: lanes
                property real pressX: 0
                readonly property bool zooming: pressed && pressedButtons === Qt.LeftButton &&
                                                edit.session.tool === "Zoomer"
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                // The Pencil at sample zoom draws samples: a precise cross,
                // where the overview's arrow would hide the point it writes.
                // Else what a press would do there: trim, fade, move, select.
                property int hoverShape: Qt.ArrowCursor
                readonly property string toolInHand: edit.session.tool
                onToolInHandChanged: if (containsMouse) hoverShape = edit.session.cursorAt(mouseX, mouseY)
                hoverEnabled: true
                cursorShape: edit.session.tool === "Zoomer" ||
                             (edit.session.tool === "Pencil" && edit.session.sampleView)
                             ? Qt.CrossCursor : hoverShape
                onPressed: (m) => {
                    pressX = m.x
                    if (m.button === Qt.RightButton) {
                        // Over an automation lane, its scale menu (ADR-0364).
                        const at = edit.session.laneAt(m.x, m.y)
                        if (at.length === 2) {
                            const p = edit.mapFromItem(parent, m.x, m.y)
                            laneScaleMenu.openAt(at[0], at[1], p.x, p.y)
                        } else {
                            // Over an audio region, its menu.
                            const r = edit.session.pickRegionAt(m.x, m.y)
                            const p = edit.mapFromItem(parent, m.x, m.y)
                            if (r.length === 2) pitchMenu.showRegion(r[0], r[1], p.x, p.y)
                        }
                        return
                    }
                    // Ctrl frees a breakpoint's value from the snap step; Alt and
                    // Shift copy and time-lock a range dragged to another track.
                    edit.session.setPointerModifiers((m.modifiers & Qt.ControlModifier) !== 0,
                                                     (m.modifiers & Qt.AltModifier) !== 0,
                                                     (m.modifiers & Qt.ShiftModifier) !== 0)
                    edit.session.press(m.x, m.y)
                }
                onPositionChanged: (m) => {
                    if (!pressed) hoverShape = edit.session.cursorAt(m.x, m.y)
                    if (!pressed || pressedButtons !== Qt.LeftButton) return
                    edit.session.setPointerModifiers((m.modifiers & Qt.ControlModifier) !== 0,
                                                     (m.modifiers & Qt.AltModifier) !== 0,
                                                     (m.modifiers & Qt.ShiftModifier) !== 0)
                    edit.session.drag(m.x, m.y)
                }
                onReleased: (m) => {
                    if (m.button === Qt.RightButton) return
                    edit.session.setPointerModifiers((m.modifiers & Qt.ControlModifier) !== 0,
                                                     (m.modifiers & Qt.AltModifier) !== 0,
                                                     (m.modifiers & Qt.ShiftModifier) !== 0)
                    edit.session.release(m.x, m.y)
                }
                onDoubleClicked: (m) => {
                    pressX = m.x
                    edit.session.doubleClick(m.x, m.y)
                }
                onWheel: (w) => {
                    // Alt zooms and Shift moves the window of the lane under the pointer.
                    // Ctrl keeps its meaning (zoom time), over a lane too.
                    if ((w.modifiers & Qt.ControlModifier) === 0 &&
                        edit.session.laneWheel(w.x, w.y, w.angleDelta.x / 3, w.angleDelta.y / 3,
                                               (w.modifiers & Qt.AltModifier) !== 0,
                                               (w.modifiers & Qt.ShiftModifier) !== 0)) return
                    edit.session.wheel(w.x, w.angleDelta.x / 3, w.angleDelta.y / 3,
                                                   (w.modifiers & Qt.ShiftModifier) !== 0,
                                                   (w.modifiers & Qt.ControlModifier) !== 0)
                }
            }
        }
    }

    // The marked point and the lines of a clip being moved, over the rulers
    // and the tracks; the mouse goes through.
    TimelineGuides {
        objectName: "timelineGuides"
        z: 4
        x: Theme.trackHeaderWidth
        width: parent.width - Theme.trackHeaderWidth
        anchors { top: rulers.top; bottom: tracks.bottom }
        rulersHeight: rulers.height
        session: edit.session
    }

    // Where the view sits in the session (ADR-0300), under the timeline only:
    // the header column does not scroll sideways.
    EditHScrollBar {
        id: hBar
        session: edit.session
        x: Theme.trackHeaderWidth
        width: parent.width - Theme.trackHeaderWidth
        anchors.bottom: samplePanel.top
    }
    // Middle button over the lanes or the headers pans the timeline with the
    // hand, sideways only (the wheel keeps vertical).
    MiddleDragPan {
        objectName: "editPanLayer"
        anchors.fill: tracks
        z: 3
        onMoved: (dx, dy) => edit.session.panBy(-dx, 0)
    }

    // Show/Hide Tracks (ADR-0106), floating over the timeline. A context
    // property, as the plug-in manager is: only this window reaches it.
    Loader {
        id: trackListLoader
        objectName: "trackListLoader"
        readonly property var views: typeof trackViews !== "undefined" ? trackViews : null
        active: views !== null
        x: edit.width - 380
        y: Theme.space6
        z: 9
        sourceComponent: TrackListWindow {
            objectName: "trackListWindow"
            views: trackListLoader.views
            session: edit.session
            shell: edit.shell
            mover: trackListLoader
        }
    }

    // The inputs an audio track records from, under the header's button.
    Loader {
        id: inputPickerHost
        objectName: "editInputPickerHost"
        anchors.fill: parent
        z: 50
        active: edit.io !== null
        sourceComponent: InputPicker { io: edit.io; notice: true }
    }

    // The bus an Out button picks, as in the Mix window.
    // Loaded only while open, so the Mix window's chooser (same item names)
    // is the only one there is the rest of the time.
    Loader {
        objectName: "editSendChooserHost"
        anchors.fill: parent
        z: 51
        active: edit.visible && edit.sends !== null && edit.sends.chooserOpen
        sourceComponent: SendChooser { sends: edit.sends }
    }

    // --- the named track heights, under a header's height button or edge ------
    MouseArea {
        anchors.fill: parent
        visible: heightMenu.visible
        z: 11
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: heightMenu.visible = false
    }
    MouseArea {
        anchors.fill: parent
        visible: laneScaleMenu.visible
        z: 11
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: laneScaleMenu.visible = false
    }
    AutomationLaneScaleMenu {
        id: laneScaleMenu
        z: 12
        shell: edit.shell
        model: edit.session
    }
    TrackHeightMenu {
        id: heightMenu
        z: 12
        views: edit.trackViewModel
    }

    ClipContextMenu {
        id: pitchMenu
        anchors.fill: parent
        z: 12
        shell: edit.shell
        session: edit.session
        pitchPanel: edit.pitchPanel
        onCommandChosen: (command) => edit.clipCommandChosen(command)
        onMixRequested: edit.session.setWindow("mix")
    }

    function showMarkerMenu(id, from, x, y) {
        const p = edit.mapFromItem(from, x, y)
        markerMenu.openAt(id, p.x, p.y)
    }
    // A press anywhere else closes it.
    MouseArea {
        anchors.fill: parent
        visible: markerMenu.visible
        z: 11
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: markerMenu.visible = false
    }
    MarkerContextMenu {
        id: markerMenu
        z: 12
        shell: edit.shell
        session: edit.session
    }

    // --- the wheel stops here while anything is open over the tracks ----------
    OverlayWatch { id: ownOverlays; scope: edit; minZ: 9 }
    WheelShield { objectName: "editWheelShield"; anchors.fill: parent; z: 8; active: edit.overlayOpen }
}
