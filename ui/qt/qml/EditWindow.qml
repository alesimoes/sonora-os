// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window: toolbar, rulers, track headers, and the timeline.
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
    // Where each track's fader feeds (SendModel); null draws no Out buttons.
    property SendModel sends: null
    property InsertModel inserts: null
    // The Header chips of the track list (TrackViewModel): bits 1 I/O, 2 Inserts,
    // 4 Sends, 8 Fader; I/O alone where the model is not wired.
    readonly property int headerViews: typeof trackViews !== "undefined" && trackViews !== null
                                       ? trackViews.headerViews : 1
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
    signal trackMenuRequested(real x, real y)
    // A track's playlist selector was clicked: the window draws its menu.
    signal playlistMenuRequested(int track, real x, real y)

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

    // --- toolbar --------------------------------------------------------------
    Rectangle {
        id: toolbar
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: Theme.toolbarHeight
        color: Theme.panel
        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }

        Row {
            id: toolRow
            anchors { left: parent.left; leftMargin: Theme.space4; verticalCenter: parent.verticalCenter }
            spacing: Theme.space4

            // Edit modes, in the order an engineer's F1-F4 reach them.
            Row {
                spacing: 2
                Repeater {
                    model: [["Shuffle", "edit.mode.shuffle"], ["Spot", "edit.mode.spot"],
                            ["Slip", "edit.mode.slip"], ["Grid", "edit.mode.grid"]]
                    SButton {
                        required property var modelData
                        text: modelData[0]
                        implicitWidth: 48
                        active: edit.session.editMode === modelData[0]
                        onClicked: edit.shell.invoke(modelData[1], -1)
                    }
                }
            }
            Row {
                spacing: 2
                Repeater {
                    model: [["Smart", "tool.smart"], ["Trim", "tool.trim"],
                            ["Select", "tool.select"], ["Grab", "tool.grab"], ["Pencil", "tool.pencil"]]
                    SButton {
                        required property var modelData
                        text: modelData[0]
                        implicitWidth: 44
                        active: edit.session.tool === modelData[0]
                        onClicked: edit.shell.invoke(modelData[1], -1)
                    }
                }
            }
            Row {
                spacing: Theme.space1
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "GRID"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; letterSpacing: 0.6 }
                }
                SButton {
                    text: edit.session.gridValue
                    implicitWidth: 44
                    bold: false
                    onClicked: edit.session.cycleGrid()
                }
            }
            NudgeButton {
                anchors.verticalCenter: parent.verticalCenter
                label: edit.session.nudgeValue
                onCycle: edit.session.cycleNudge()
            }
            // The shapes the no-dialog fade keys make, shown because a key
            // that makes an unseen shape would be guessing on the operator's
            // behalf. Laid out as the selection fields are, a caption over
            // its value, to keep the toolbar to one width at 1280 px; a
            // click on the value picks the next shape.
            Row {
                spacing: Theme.space3
                Repeater {
                    model: [["FADE", "fadeShape"], ["X-FADE", "crossfadeShape"]]
                    Column {
                        id: shapeField
                        required property var modelData
                        width: 60   // the longest shape's name, so a click moves nothing beside it
                        objectName: modelData[1]
                        Text {
                            text: shapeField.modelData[0]
                            color: Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                        }
                        Text {
                            text: shapeField.modelData[1] === "fadeShape" ? edit.session.fadeShape
                                                                          : edit.session.crossfadeShape
                            color: shapeArea.containsMouse ? Theme.accent : Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; underline: shapeArea.containsMouse }
                            MouseArea {
                                id: shapeArea
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: shapeField.modelData[1] === "fadeShape"
                                           ? edit.session.cycleFadeShape()
                                           : edit.session.cycleCrossfadeShape()
                            }
                        }
                    }
                }
                // Crossing curves: the Fades dialog (Ctrl+F). An icon, not a
                // word, to keep the toolbar to one width at 1280 px.
                SButton {
                    objectName: "fadesButton"
                    anchors.verticalCenter: parent.verticalCenter
                    implicitWidth: 22
                    onClicked: edit.shell.invoke("edit.fades", -1)
                    Canvas {
                        anchors.centerIn: parent
                        width: 14; height: 12
                        onPaint: {
                            const c = getContext("2d")
                            c.reset()
                            c.lineWidth = 1.5
                            c.strokeStyle = Theme.text
                            c.beginPath(); c.moveTo(0, 11); c.quadraticCurveTo(7, 11, 14, 1); c.stroke()
                            c.beginPath(); c.moveTo(0, 1); c.quadraticCurveTo(7, 1, 14, 11); c.stroke()
                        }
                    }
                }
            }
            Row {
                spacing: 2
                SButton { text: "−"; implicitWidth: 24; fontPx: Theme.textTitle; onClicked: edit.shell.invoke("zoom.out", -1) }
                SButton { text: "+"; implicitWidth: 24; fontPx: Theme.textTitle; onClicked: edit.shell.invoke("zoom.in", -1) }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: Theme.space2
                    text: edit.session.zoomText
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }
            }
            Row {
                spacing: Theme.space3
                Repeater {
                    model: [["START", edit.session.selectionStart], ["END", edit.session.selectionEnd],
                            ["LENGTH", edit.session.selectionLength]]
                    Column {
                        required property var modelData
                        Text {
                            text: modelData[0]
                            color: Theme.textTertiary
                            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
                        }
                        Text {
                            text: modelData[1]
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                        }
                    }
                }
            }
        }
        // Elided rather than drawn under the selection fields when the
        // window is narrow.
        Text {
            objectName: "sessionName"
            anchors {
                left: toolRow.right; leftMargin: Theme.space4
                right: parent.right; rightMargin: Theme.space4
                verticalCenter: parent.verticalCenter
            }
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideMiddle
            text: edit.session.sessionName
            color: edit.session.synthetic ? Theme.caution : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
    }

    // --- rulers ---------------------------------------------------------------
    Column {
        id: rulers
        anchors { left: parent.left; right: parent.right; top: toolbar.bottom }
        Repeater {
            model: ["Timecode", "Bars|Beats", "Min:Secs"]
            Item {
                required property int index
                required property string modelData
                width: rulers.width
                height: Theme.rulerHeight
                Rectangle {
                    width: Theme.trackHeaderWidth; height: parent.height
                    color: Theme.panel
                    Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
                    Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
                    Text {
                        anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                        text: modelData
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                    }
                }
                Ruler {
                    objectName: "ruler" + index
                    x: Theme.trackHeaderWidth
                    width: parent.width - Theme.trackHeaderWidth
                    height: parent.height
                    session: edit.session
                    format: index
                    MouseArea { anchors.fill: parent; onClicked: (m) => edit.session.rulerClick(m.x) }
                    // Loop (neutral) and punch (record colour) ranges, hidden when unset.
                    Rectangle {
                        objectName: "loopBand" + index
                        visible: edit.transport !== null && edit.transport.loopSet
                        x: visible ? edit.transport.loopStartSeconds * edit.rollPixelsPerSecond : 0
                        width: visible ? (edit.transport.loopEndSeconds - edit.transport.loopStartSeconds) * edit.rollPixelsPerSecond : 0
                        height: 4
                        anchors.bottom: parent.bottom
                        color: Theme.textSecondary
                        opacity: 0.8
                    }
                    Rectangle {
                        objectName: "punchBand" + index
                        visible: edit.transport !== null && edit.transport.punchSet
                        x: visible ? edit.transport.punchStartSeconds * edit.rollPixelsPerSecond : 0
                        width: visible ? (edit.transport.punchEndSeconds - edit.transport.punchStartSeconds) * edit.rollPixelsPerSecond : 0
                        height: 4
                        anchors.top: parent.top
                        color: Theme.record
                        opacity: 0.8
                    }
                    // Option-drag sets pre/post-roll; plain press falls through above.
                    RollDragArea {
                        anchors.fill: parent
                        session: edit.session
                        maths: edit.rollMaths
                        pixelsPerSecond: edit.rollPixelsPerSecond
                    }
                }
            }
        }
        // Tempo and Meter, from the session's tempo map: what the bars and
        // the grid above and below are read through. A click puts the
        // insertion point there, as on the time rulers; a change is edited
        // with Tempo… in the Edit menu.
        Repeater {
            model: ["Tempo", "Meter"]
            Item {
                required property int index
                required property string modelData
                width: rulers.width
                height: Theme.rulerHeight
                Rectangle {
                    width: Theme.trackHeaderWidth; height: parent.height
                    color: Theme.panel
                    Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
                    Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
                    Text {
                        anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                        text: modelData
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                    }
                }
                ConductorRuler {
                    id: conductorRuler
                    objectName: index === 0 ? "tempoRuler" : "meterRuler"
                    x: Theme.trackHeaderWidth
                    width: parent.width - Theme.trackHeaderWidth
                    height: parent.height
                    session: edit.session
                    kind: index
                    MouseArea { anchors.fill: parent; onClicked: (m) => edit.session.rulerClick(m.x) }
                    // Editing on the ruler (ADR-0140), ui/conductor/qt's editor laid
                    // over it; where that module is not built, the click above stays.
                    Component.onCompleted: {
                        if (editorQml === "") return
                        const e = Qt.createQmlObject(editorQml, conductorRuler, "qrc:/sonora/qml/ConductorRulerEdit.qml")
                        e.objectName = objectName + "Edit"
                        e.session = edit.session
                        e.shell = edit.shell
                        e.ruler = conductorRuler
                        e.host = edit
                    }
                }
            }
        }
        // The tempo track (tempo.track): the map as a line, a ramp a slope.
        // Edited with Tempo… (tempo.edit) at the insertion point or on the
        // selected range; a click puts the insertion point there.
        Item {
            objectName: "tempoTrack"
            visible: edit.session.tempoTrackShown
            width: rulers.width
            height: visible ? 56 : 0
            Rectangle {
                width: Theme.trackHeaderWidth; height: parent.height
                color: Theme.panel
                Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
                Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
                Text {
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: "Tempo Track"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                }
            }
            ConductorRuler {
                objectName: "tempoTrackLine"
                x: Theme.trackHeaderWidth
                width: parent.width - Theme.trackHeaderWidth
                height: parent.height
                session: edit.session
                kind: 2
                MouseArea { anchors.fill: parent; onClicked: (m) => edit.session.rulerClick(m.x) }
            }
        }
        // Markers: a click on one recalls it, Alt-click clears it, as
        // Option-click does in Pro Tools; "+" adds one, as Enter does.
        Item {
            width: rulers.width
            height: Theme.rulerHeight
            Rectangle {
                width: Theme.trackHeaderWidth; height: parent.height
                color: Theme.panel
                Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
                Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
                SButton {
                    objectName: "markerAdd"
                    anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: "+"; implicitWidth: 20; implicitHeight: 16; fontPx: Theme.textSmall
                    onClicked: edit.shell.invoke("marker.add", -1)
                }
                Text {
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: "Markers"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                }
            }
            MarkerRuler {
                objectName: "markerRuler"
                x: Theme.trackHeaderWidth
                width: parent.width - Theme.trackHeaderWidth
                height: parent.height
                session: edit.session
                MouseArea {
                    anchors.fill: parent
                    onClicked: (m) => edit.session.markerRulerClick(m.x, (m.modifiers & Qt.AltModifier) !== 0)
                }
            }
        }
    }

    // --- Sample Edit panel (ADR-0096) ------------------------------------------
    // Under the timeline while it shows samples: the engine's sample.* edits
    // on the range, each the command its key sends. A button is live only
    // while the range lies inside one clip, the one thing every verb needs;
    // the reason is written beside them rather than left for a click to find.
    // A refusal from the engine is a held notice (ShellModel), not this bar.
    Rectangle {
        id: samplePanel
        objectName: "samplePanel"
        visible: edit.session.sampleView
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: visible ? Theme.toolbarHeight : 0
        color: Theme.panel
        Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top } height: 1; color: Theme.borderSubtle }

        // trackRows is read so a clip moved under the range re-asks: it
        // changes with every revision, sampleEditable with the selection.
        readonly property bool editable: { void edit.session.trackRows; return edit.session.sampleEditable }

        function run(command, withLevel) {
            if (!editable) return
            if (withLevel) edit.shell.invokeWith(command, -1, levelInput.text)
            else edit.shell.invoke(command, -1)
        }

        Row {
            id: sampleRow
            anchors { left: parent.left; leftMargin: Theme.space4; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2

            Text {
                anchors.verticalCenter: parent.verticalCenter
                rightPadding: Theme.space2
                text: "SAMPLE EDIT"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; letterSpacing: 0.6 }
            }
            Repeater {
                model: [["Repair", "sample.repair"], ["Silence", "sample.silence"],
                        ["Reverse", "sample.reverse"], ["Invert", "sample.invert"],
                        ["Fade In", "sample.fade_in"], ["Fade Out", "sample.fade_out"]]
                SButton {
                    required property var modelData
                    objectName: "sample_" + modelData[1].slice(7)
                    text: modelData[0]
                    implicitWidth: 62
                    enabled: samplePanel.editable
                    available: samplePanel.editable
                    onClicked: samplePanel.run(modelData[1], false)
                }
            }
            Rectangle { width: 1; height: 20; anchors.verticalCenter: parent.verticalCenter; color: Theme.borderSubtle }
            // The level Gain changes by and Normalize brings the peak to.
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 64; height: 24
                radius: Theme.radiusSmall
                color: Theme.window
                border.color: levelInput.activeFocus ? Theme.accent : Theme.borderSubtle
                opacity: samplePanel.editable ? 1.0 : 0.45
                TextInput {
                    id: levelInput
                    objectName: "sampleLevelInput"
                    anchors { fill: parent; leftMargin: Theme.space2; rightMargin: 22 }
                    verticalAlignment: TextInput.AlignVCenter
                    horizontalAlignment: TextInput.AlignRight
                    clip: true
                    enabled: samplePanel.editable
                    text: "-3"
                    color: Theme.text
                    selectionColor: Theme.selectionFill
                    selectedTextColor: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                    // Typing "-3" must not reach the key map and nudge a clip.
                    onActiveFocusChanged: edit.shell.setTextEntry(activeFocus)
                    Keys.onEscapePressed: focus = false
                }
                Text {
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: "dB"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
            Repeater {
                model: [["Gain", "sample.gain"], ["Normalize", "sample.normalize"]]
                SButton {
                    required property var modelData
                    objectName: "sample_" + modelData[1].slice(7)
                    text: modelData[0]
                    implicitWidth: 72
                    enabled: samplePanel.editable
                    available: samplePanel.editable
                    onClicked: samplePanel.run(modelData[1], true)
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: Theme.space2
                visible: !samplePanel.editable
                text: "Select a range inside one clip"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }

    // --- tracks ---------------------------------------------------------------
    Item {
        id: tracks
        anchors { left: parent.left; right: parent.right; top: rulers.bottom; bottom: samplePanel.top }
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
                                width: parent.width - 2 * Theme.space3 - toMain.width - Theme.space1
                                elide: Text.ElideRight
                                text: takeHeader.modelData
                                color: Theme.text
                                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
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

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                // The Pencil at sample zoom draws samples: a precise cross,
                // where the overview's arrow would hide the point it writes.
                cursorShape: edit.session.tool === "Pencil" && edit.session.sampleView
                             ? Qt.CrossCursor : Qt.ArrowCursor
                onPressed: (m) => edit.session.press(m.x, m.y)
                onPositionChanged: (m) => { if (pressed) edit.session.drag(m.x, m.y) }
                onReleased: (m) => edit.session.release(m.x, m.y)
                onDoubleClicked: (m) => edit.session.doubleClick(m.x, m.y)
                onWheel: (w) => edit.session.wheel(w.x, w.angleDelta.x / 3, w.angleDelta.y / 3,
                                                   (w.modifiers & Qt.ShiftModifier) !== 0,
                                                   (w.modifiers & Qt.ControlModifier) !== 0)
            }
        }
    }

    // Show/Hide Tracks (ADR-0106), floating over the timeline. A context
    // property, as the plug-in manager is: only this window reaches it.
    Loader {
        id: trackListLoader
        objectName: "trackListLoader"
        readonly property var views: typeof trackViews !== "undefined" ? trackViews : null
        active: views !== null
        x: edit.width - 380
        y: Theme.toolbarHeight + Theme.space6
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
}
