// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one bar above both windows (ADR-0250): window switch, menus, transport,
// counter and loop/punch toggles, edit modes, tools, grid and nudge, and on
// the right the dropout badge, Take, the "..." menu and the collapse chevron.
// Every button sends what its key sends, through the router. What must never
// be missed (xruns, overruns, record, a dead engine) is in the bar and in the
// folded strip, never only in the overflow menu.
import QtQuick
import Sonora

Rectangle {
    id: bar
    objectName: "toolbar"
    required property ShellModel shell
    required property SessionModel session
    // Null where no Transport window is wired: then the button is not shown.
    property TransportModel transport: null
    // Folded to a thin strip (UI-local, not persisted).
    property bool collapsed: false
    function toggleCollapsed() { collapsed = !collapsed }
    // Open lists the sessions folder in a panel the window owns.
    signal openRequested()
    // The menus are drawn by the window, under the point given.
    signal fileMenuRequested(real x, real y)
    property bool fileMenuOpen: false
    signal editMenuRequested(real x, real y)
    property bool editMenuOpen: false
    signal trackMenuRequested(real x, real y)
    property bool trackMenuOpen: false
    signal setupMenuRequested(real x, real y)
    property bool setupMenuOpen: false
    // Room kept at the right end for what the window puts there (the
    // condition chip and the notification bell).
    property real trailingReserve: 0

    // Below this width Zoomer and Scrubber move to the overflow menu, and
    // Take is dropped from the bar (it is on the Transport window).
    readonly property bool compact: width < 1400
    // Wide enough for Start/End/Length inline (one 11 px line).
    readonly property bool wide: width > 1600
    // Under 1560 px, with a record-mode chip on or the window controls shown:
    // Open (which File also has) gives its room to them. The counter is
    // never narrowed: it shows the whole position at every width.
    readonly property bool tight: width < 1560 && (frameless || (transport !== null
                                  && (transport.quickPunch || transport.inputOnly)))
    // Both at once: the dropdowns narrow and the Transport window button (also
    // on Window > Transport) goes, so nothing overlaps at 1280 px.
    readonly property bool tighter: tight && frameless && transport !== null
                                    && (transport.quickPunch || transport.inputOnly)
    // A desktop window without a frame (ADR-0250): the bar then carries the
    // window controls and drags the window. The kiosk never sets the flag.
    readonly property var win: Window.window
    // Read when the window is known, not bound: QWindow::flags has no change
    // signal, so a binding on it warns at every start (ui_qml_startup_silent)
    // and would never run again anyway. main.cpp sets the flag before the load.
    property bool frameless: false
    function readFrameless() { frameless = win !== null && (win.flags & Qt.FramelessWindowHint) !== 0 }
    onWinChanged: readFrameless()
    Component.onCompleted: readFrameless()
    readonly property int dropouts: shell.engineAlive ? shell.xruns + shell.overruns : 0

    height: collapsed ? Theme.barCollapsedHeight : Theme.barHeight
    color: Theme.panel

    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 1
        color: Theme.borderSubtle
    }
    // The soft edge under the bar, its only depth.
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: parent.bottom }
        height: 3
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.shadow }
            GradientStop { position: 1; color: "transparent" }
        }
        z: 10
    }

    // Why Record was refused, held until the next Record or Stop; over the
    // window below the bar, as the status line is too brief for it.
    Rectangle {
        objectName: "recordRefusal"
        visible: bar.shell.recordRefusal.length > 0
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.bottom; topMargin: Theme.space2 }
        width: refusalText.implicitWidth + 2 * Theme.space3
        height: refusalText.implicitHeight + Theme.space2
        radius: Theme.radius
        color: Theme.alarmSurface
        border.color: Theme.alarm
        z: 20
        Text {
            id: refusalText
            objectName: "recordRefusalText"
            anchors.centerIn: parent
            text: bar.shell.recordRefusal
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
        }
    }

    // Empty bar area moves the window; a double click maximizes or restores.
    // Buttons sit above it and take their own presses.
    DragHandler {
        enabled: bar.frameless && bar.win !== null
        target: null
        onActiveChanged: if (active) bar.win.startSystemMove()
    }
    TapHandler {
        enabled: bar.frameless && bar.win !== null
        onDoubleTapped: bar.toggleMaximized()
    }
    WindowEdges { parent: bar.parent; anchors.fill: parent; active: bar.frameless }

    function toggleMaximized() {
        if (win.visibility === Window.Maximized) win.showNormal()
        else win.showMaximized()
    }

    component Sep: Item {
        width: bar.tight ? 3 : (bar.compact ? 5 : 9); height: Theme.barHeight
        Rectangle { anchors.centerIn: parent; width: 1; height: 20; color: Theme.borderSubtle }
    }
    component MenuButton: SButton {
        implicitHeight: 24
        fontPx: Theme.textSmall
        anchors.verticalCenter: parent.verticalCenter
    }

    // --- expanded -------------------------------------------------------------
    Row {
        id: left
        objectName: "barLeft"
        visible: !bar.collapsed
        anchors { left: parent.left; leftMargin: Theme.space4; verticalCenter: parent.verticalCenter }
        height: Theme.barHeight
        spacing: 0

        // 1 Window: Edit and Mix are one toggle; the one showing is lit.
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            ToolIconButton {
                objectName: "windowEdit"
                shell: bar.shell; icon: "window-edit"; name: "Edit window"
                command: bar.session.window === "edit" ? "" : "window.toggle_mix_edit"
                active: bar.session.window === "edit"
                onClicked: if (active) bar.shell.say("Edit window is showing")
            }
            ToolIconButton {
                objectName: "windowMix"
                shell: bar.shell; icon: "window-mix"; name: "Mix window"
                command: bar.session.window === "mix" ? "" : "window.toggle_mix_edit"
                active: bar.session.window === "mix"
                onClicked: if (active) bar.shell.say("Mix window is showing")
            }
            ToolIconButton {
                objectName: "transportButton"
                visible: bar.transport !== null && !bar.tighter
                shell: bar.shell; icon: "window-transport"; name: "Transport window"; command: "window.transport"
                active: bar.transport !== null && bar.transport.open
            }
        }
        Sep {}
        // 2 Menus
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            MenuButton {
                id: fileMenuButton
                objectName: "fileMenuButton"
                text: "File"; implicitWidth: 38
                active: bar.fileMenuOpen
                onClicked: { const p = mapToItem(null, 0, height); bar.fileMenuRequested(p.x, p.y) }
            }
            MenuButton {
                objectName: "openButton"
                text: "Open"; implicitWidth: 42; visible: !bar.tight
                onClicked: bar.openRequested()
            }
            MenuButton {
                id: editMenuButton
                objectName: "editMenuButton"
                text: "Edit"; implicitWidth: 38
                active: bar.editMenuOpen
                onClicked: { const p = mapToItem(null, 0, height); bar.editMenuRequested(p.x, p.y) }
            }
            MenuButton {
                id: trackMenuButton
                objectName: "trackMenuButton"
                text: "Track"; implicitWidth: 44
                active: bar.trackMenuOpen
                onClicked: { const p = mapToItem(null, 0, height); bar.trackMenuRequested(p.x, p.y) }
            }
            MenuButton {
                id: setupMenuButton
                objectName: "setupMenuButton"
                text: "Setup"; implicitWidth: 46
                active: bar.setupMenuOpen
                onClicked: { const p = mapToItem(null, 0, height); bar.setupMenuRequested(p.x, p.y) }
            }
        }
        Sep {}
        // 3 Transport. Stop shows no key: it shares Space with Play.
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            ToolIconButton { shell: bar.shell; icon: "rewind"; name: "Return to zero"; command: "transport.return_to_zero" }
            ToolIconButton { shell: bar.shell; icon: "stop"; name: "Stop"; command: "transport.stop"; showKey: false }
            ToolIconButton { shell: bar.shell; icon: "play"; name: "Play"; command: "transport.toggle_play" }
            RecordButton {
                id: recordButton
                objectName: "barRecord"
                shell: bar.shell
                anchors.verticalCenter: parent.verticalCenter
                implicitWidth: 28; implicitHeight: 28; fontPx: Theme.textTitle
                ready: bar.shell.recordReady
                recording: bar.shell.recording
                HoverHandler { id: recordHover }
                Tip {
                    shown: recordHover.hovered
                    text: bar.shell.keyFor(bar.shell.recordCommand).length > 0
                          ? "Record (" + bar.shell.keyFor(bar.shell.recordCommand) + ")" : "Record"
                }
            }
        }
        Sep {}
        // 4 Counter. A click on the digits types a position; one beside
        // them cycles the format, as the arrow beside Pro Tools' counter does.
        Rectangle {
            id: counterBox
            anchors.verticalCenter: parent.verticalCenter
            objectName: "counterBox"
            // From the font, not a constant: the widest position and the
            // widest caption of any format, so a real display's metrics
            // (DPI, scale, fallback font) cannot spill the digits out.
            readonly property real innerWidth: Math.ceil(Math.max(
                widest.maxValue, widest.maxCaption)) + 4
            width: innerWidth + 12; height: 34
            clip: true
            radius: Theme.radius
            color: Theme.sunken
            border.color: Theme.borderSubtle
            MouseArea { anchors.fill: parent; onClicked: bar.session.cycleMainCounter() }
            // Unseen: the widest text each format can show, in the fonts the
            // counter draws with.
            Item {
                id: widest
                objectName: "counterProbes"
                visible: false
                readonly property var values: ["999|16|999", "00:00:00:00", "9:59:59.999", "999999999999"]
                readonly property var captions: ["BARS|BEATS ▾", "TIMECODE ▾", "MIN:SECS ▾", "SAMPLES ▾"]
                readonly property real maxValue: Math.max(v0.implicitWidth, v1.implicitWidth,
                                                         v2.implicitWidth, v3.implicitWidth)
                readonly property real maxCaption: Math.max(c0.implicitWidth, c1.implicitWidth,
                                                           c2.implicitWidth, c3.implicitWidth)
                component V: Text {
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.Medium; features: { "tnum": 1 } }
                }
                component C: Text {
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; letterSpacing: 0.6 }
                }
                V { id: v0; text: widest.values[0] }
                V { id: v1; text: widest.values[1] }
                V { id: v2; text: widest.values[2] }
                V { id: v3; text: widest.values[3] }
                C { id: c0; text: widest.captions[0] }
                C { id: c1; text: widest.captions[1] }
                C { id: c2; text: widest.captions[2] }
                C { id: c3; text: widest.captions[3] }
            }
            Text {
                id: caption
                objectName: "mainCounterCaption"
                // Open, the caption says what the field takes, or why what
                // was typed is not a position: held under the bar, as it
                // needs room the field has not.
                readonly property bool held: mainCounter.refused || mainCounter.editing
                x: held ? 0 : 6
                y: held ? counterBox.height + Theme.space2 : 0
                width: held ? Math.max(180, implicitWidth + 12) : counterBox.width - 12
                leftPadding: held ? 6 : 0
                height: held ? implicitHeight + Theme.space2 : 13
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                // Last resort on an odd display: shrink, never overflow.
                fontSizeMode: held ? Text.FixedSize : Text.Fit
                minimumPixelSize: 7
                z: 30
                text: mainCounter.refused ? mainCounter.reason
                    : mainCounter.editing ? bar.session.counterEntryHint
                    : bar.session.mainCounterFormat + " ▾"
                color: mainCounter.refused ? Theme.alarm
                     : mainCounter.editing ? Theme.textSecondary : Theme.textTertiary
                font {
                    family: Theme.fontFamily; pixelSize: Theme.textCaption; letterSpacing: 0.6
                    capitalization: held ? Font.MixedCase : Font.AllUppercase
                }
                Rectangle {
                    z: -1
                    visible: caption.held
                    anchors.fill: parent
                    radius: Theme.radius
                    color: Theme.raised
                    border.color: mainCounter.refused ? Theme.alarm : Theme.borderSubtle
                }
            }
            CounterField {
                id: mainCounter
                objectName: "mainCounter"
                // Under the format caption, the whole width: a position is
                // never cut ("1|2|448", "00:00:00:00").
                anchors { right: parent.right; rightMargin: 6; top: parent.top; topMargin: 14 }
                height: Math.min(counterBox.height - 15, Math.ceil(naturalHeight))
                width: counterBox.width - 12
                fontPx: Theme.textTitle
                shell: bar.shell
                session: bar.session
                // A dead engine's playhead is not current; the counter then
                // shows the insertion point, which is ours.
                text: bar.session.mainCounter
                textColour: bar.shell.recording ? Theme.record : Theme.text
            }
        }
        // Loop Record is shown apart from Loop in every profile: it alone
        // makes Record a loop take (ADR-0016), and a take must never be armed
        // as one invisibly. Quick punch and input-only change what Record
        // does, so they show only while on.
        Row {
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: Theme.space2
            spacing: 2
            ToolIconButton {
                objectName: "barLoop"
                shell: bar.shell; icon: "loop"
                name: bar.shell.cycleMode ? "Cycle playback" : "Loop playback"
                command: bar.shell.cycleMode ? "transport.toggle_cycle" : "transport.toggle_loop"
                active: bar.session.loopOn
            }
            ToolIconButton {
                objectName: "barLoopRecord"
                shell: bar.shell; icon: "loop-record"; name: "Loop record"; command: "transport.toggle_loop_record"
                active: bar.session.loopRecordOn
                activeColour: Theme.record
            }
            // Lit while the session has a punch range; unlit, a press makes
            // the Edit selection the range, lit it clears it.
            ToolIconButton {
                objectName: "barPunch"
                shell: bar.shell; icon: "punch"; name: "Punch range"
                command: bar.session.punchOn ? "transport.clear_punch" : "transport.punch_selection"
                active: bar.session.punchOn
                activeColour: Theme.record
            }
            ToolIconButton {
                objectName: "barQuickPunch"
                visible: bar.transport !== null && bar.transport.quickPunch
                shell: bar.shell; icon: "quick-punch"; name: "QuickPunch"; command: "transport.toggle_quick_punch"
                active: true
                activeColour: Theme.record
            }
            ToolIconButton {
                objectName: "barInputOnly"
                visible: bar.transport !== null && bar.transport.inputOnly
                shell: bar.shell; icon: "input-only"; name: "Input only monitoring"; command: "transport.toggle_input_only"
                active: true
            }
        }
        Sep {}
        // 5 Edit modes, in the order F1-F4 reach them.
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Repeater {
                model: [["Shuffle", "mode-shuffle", "edit.mode.shuffle"], ["Slip", "mode-slip", "edit.mode.slip"],
                        ["Spot", "mode-spot", "edit.mode.spot"], ["Grid", "mode-grid", "edit.mode.grid"]]
                ToolIconButton {
                    required property var modelData
                    shell: bar.shell; name: modelData[0]; label: modelData[0]; icon: modelData[1]; command: modelData[2]
                    active: bar.session.editMode === modelData[0]
                }
            }
        }
        Sep {}
        // 6 Tools, in Pro Tools' order.
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Repeater {
                model: [["Zoomer", "tool-zoomer", "tool.zoom", true], ["Trim", "tool-trim", "tool.trim", false],
                        ["Select", "tool-selector", "tool.select", false], ["Grab", "tool-grabber", "tool.grab", false],
                        ["Scrubber", "tool-scrubber", "tool.scrub", true], ["Pencil", "tool-pencil", "tool.pencil", false],
                        ["Smart", "tool-smart", "tool.smart", false]]
                ToolIconButton {
                    required property var modelData
                    visible: !(modelData[3] && bar.compact)
                    shell: bar.shell; name: modelData[0] === "Smart" ? "Smart tool" : modelData[0]
                    icon: modelData[1]; command: modelData[2]
                    active: bar.session.tool === modelData[0]
                }
            }
        }
        Sep {}
        // 7 Grid and Nudge: pick from the list.
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            ToolbarDropdown {
                objectName: "gridDropdown"
                implicitWidth: bar.tight ? 50 : 62; caption: "GRID"; value: bar.session.gridValue; values: bar.session.gridValues()
                onPicked: (v) => bar.session.setGridValue(v)
            }
            ToolbarDropdown {
                objectName: "nudgeDropdown"
                implicitWidth: bar.tight ? 50 : 62; caption: "NUDGE"; value: bar.session.nudgeValue; values: bar.session.nudgeValues()
                onPicked: (v) => bar.session.setNudgeValue(v)
            }
        }
    }

    // Wide windows show the selection fields in the bar, in one line.
    Text {
        id: selectionLine
        objectName: "selectionLine"
        visible: bar.wide && !bar.collapsed
        anchors { left: left.right; leftMargin: Theme.space4; verticalCenter: parent.verticalCenter }
        text: "S " + bar.session.selectionStart + "  E " + bar.session.selectionEnd
              + "  L " + bar.session.selectionLength
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
    }

    Row {
        id: right
        objectName: "barRight"
        visible: !bar.collapsed
        anchors { right: parent.right; rightMargin: Theme.space4 + bar.trailingReserve; verticalCenter: parent.verticalCenter }
        spacing: Theme.space2
        Text {
            objectName: "engineDead"
            anchors.verticalCenter: parent.verticalCenter
            visible: !bar.shell.engineAlive
            text: "NO ENGINE"
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
        }
        // The engine's own health line (a device lost, a write failing): an
        // alarm, so it is here and not in the overflow menu.
        Text {
            objectName: "healthText"
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.shell.healthText.length > 0
            width: Math.min(implicitWidth, 200)
            elide: Text.ElideLeft
            text: bar.shell.healthText
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
        }
        DropoutBadge {
            objectName: "xrunBadge"
            anchors.verticalCenter: parent.verticalCenter
            shell: bar.shell
        }
        Text {
            objectName: "takeText"
            anchors.verticalCenter: parent.verticalCenter
            visible: !bar.compact && !(bar.frameless && bar.width < 1600)
            // Reserved: "Take 9" and "Take 10" take the same room, so the
            // cluster never grows into the left one.
            width: 56
            elide: Text.ElideRight
            text: "Take " + (bar.shell.engineAlive ? bar.shell.take : "--")
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        ToolIconButton {
            id: overflowButton
            objectName: "overflowButton"
            shell: bar.shell; icon: "overflow"; name: "More"
            active: overflow.open
            onClicked: overflow.open = !overflow.open
            onHotChanged: overflow.anchorHovered = hot
        }
        ToolIconButton {
            objectName: "collapseButton"
            // Folding is also the chevron on the strip's own return; where a
            // frameless 1280 px bar has no room, the window controls win.
            visible: !(bar.compact && bar.frameless)
            shell: bar.shell; icon: "chevron-up"; name: "Collapse toolbar"
            onClicked: bar.toggleCollapsed()
        }
        // Compact window controls, only where the window has no frame.
        Row {
            visible: bar.frameless
            anchors.verticalCenter: parent.verticalCenter
            spacing: 0
            ToolIconButton {
                objectName: "windowMinimize"
                shell: bar.shell; icon: "window-minimize"; name: "Minimize"
                onClicked: bar.win.showMinimized()
            }
            ToolIconButton {
                objectName: "windowMaximize"
                shell: bar.shell; icon: "window-maximize"
                name: bar.win !== null && bar.win.visibility === Window.Maximized ? "Restore" : "Maximize"
                onClicked: bar.toggleMaximized()
            }
            ToolIconButton {
                objectName: "windowClose"
                shell: bar.shell; icon: "window-close"; name: "Close"
                activeColour: Theme.record
                onClicked: bar.win.close()
            }
        }
    }

    ToolbarOverflow {
        id: overflow
        objectName: "overflowMenu"
        shell: bar.shell
        session: bar.session
        transport: bar.transport
        compact: bar.compact
        showSelection: !bar.wide
        anchors { right: parent.right; rightMargin: Theme.space4; top: parent.bottom; topMargin: Theme.space1 }
    }

    // --- collapsed: chevron, record dot, dropouts, counter ----------------------
    Row {
        id: strip
        objectName: "collapsedStrip"
        visible: bar.collapsed
        anchors { left: parent.left; leftMargin: Theme.space4; verticalCenter: parent.verticalCenter }
        spacing: Theme.space3
        Item {
            width: 16; height: Theme.barCollapsedHeight
            Icon {
                anchors.centerIn: parent
                width: 12; height: 12
                name: "chevron-down"
                color: Theme.textSecondary
            }
            MouseArea {
                objectName: "expandButton"
                anchors.fill: parent
                onClicked: bar.toggleCollapsed()
            }
            Accessible.role: Accessible.Button
            Accessible.name: "Expand toolbar"
        }
        Rectangle {
            objectName: "recordDot"
            anchors.verticalCenter: parent.verticalCenter
            width: 8; height: 8; radius: 4
            color: bar.shell.recording ? Theme.record : "transparent"
            border.color: bar.shell.recordReady || bar.shell.recording ? Theme.record : Theme.borderStrong
        }
        DropoutBadge {
            objectName: "xrunBadgeStrip"
            anchors.verticalCenter: parent.verticalCenter
            shell: bar.shell
            small: true
        }
        Text {
            objectName: "collapsedCounter"
            anchors.verticalCenter: parent.verticalCenter
            text: bar.session.mainCounter
            color: bar.shell.recording ? Theme.record : Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; features: { "tnum": 1 } }
        }
    }
}
