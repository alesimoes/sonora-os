// SPDX-License-Identifier: GPL-3.0-or-later
//
// The editor of one insert, built from the engine's catalog alone
// (ADR-0011 §2.6, ADR-0012 §8, ADR-0057), the same for every plugin: the
// controls grouped in the sections the plugin declares, each drawn as the
// plugin asks (a knob, a fader, a switch, a row of choices) or, when it
// says nothing, a knob for a continuous parameter, a switch for a toggle, a
// row of choices for a few labelled steps. Values show with their unit.
// Dragging a control sends PluginParameterChange while it moves and records
// the end of the gesture in the session; Alt-click returns it to its
// default; a double-click does too, the wheel moves a control under the
// pointer (Shift for fine) and a double-click on a readout types a value.
//
// What the plugin publishes is drawn by InsertTelemetry: the curves
// (an EQ's response, a compressor's transfer curve) and the meters (gain
// reduction, input and output level), from the telemetry the engine
// forwards, each graph with a title and named axes. Nothing with no data is
// drawn (an empty plot reads as silence): one line says it is waiting. The
// graphs sit above the controls while the plug-in runs and has data, and
// below them otherwise; a faulted plug-in leads with its reason. The input
// and output levels are a fixed column on the right of the scroll area, kept
// (dimmed, "no data") when nothing arrives so nothing jumps. The header carries bypass and
// A/B compare: B starts as a copy of A, and each switch plays the other set
// as one gesture. The row below them is PresetBar, the presets of our own
// plug-ins (ADR-0393). Escape closes the panel.
//
// A plug-in that declares a band layout (a multiband) draws its parameters as
// BandPanel: the crossover strip and one coloured column per band.
//
// A faulted insert shows the engine's reason at the top with what can be
// done about it: retry the chain, take the insert out of it, or remove it.
//
// One of our own processors with a designed faceplate (SN-Lume, SN-Talon,
// SN-Aurea; FaceplateView) leads with it, across the panel, which widens for
// it; the generic sections under it list only what the faceplate does not
// carry, and "Controls" in the header swaps the faceplate for all of them.
//
// Editor opens the plug-in's own window through the engine (ADR-0088); the
// banner under the header says whether it is opening or open, or why it
// cannot open or closed, and these controls stay as its stand-in.
import QtQuick
import Sonora

Item {
    id: panelRoot
    required property ShellModel shell
    property InsertModel inserts: null
    // AS Root's note map (ADR-0413), null where not wired.
    property var rootMap: null
    signal rootMapRequested(int track, int slot)
    // AS Drum Trigger's "Make a kit...", and whether the shell has the window.
    property bool drumKitAvailable: false
    signal drumKitRequested(int track, int slot)
    readonly property var info: inserts !== null ? inserts.panelSlotInfo : ({})
    readonly property var editor: inserts !== null ? inserts.panelEditor : ({})
    readonly property bool banded: inserts !== null && inserts.panelBands.active === true
    readonly property bool trimmed: inserts !== null && inserts.panelTrim.active === true
    // Set by a window that has its own overlay (a menu, a dialog) open over
    // this panel; with it no wheel turn changes a value.
    property bool externalOverlay: false
    readonly property bool overlayOpen: externalOverlay || stacked.open || presetBar.menuOpen
    // The width the handle returns to on a double-click (kPanelDefaultWidth).
    readonly property int defaultWidth: 456
    // The width dragged to while a faceplate shows; 0: as wide as there is. Kept
    // apart from the plain panel's, which stops short of a faceplate's size.
    property real faceWidth: 0
    // Floating: the panel lifted off the right edge into a window of its own over
    // the mixer (moved by its title, sized by its corner), so the strips stay in
    // reach while a plug-in is being worked. The place and size are kept for the
    // session and used again each time it is floated or reopened.
    property bool floating: false
    property real floatX: -1
    property real floatY: 0
    property real floatWidth: 0
    property real floatHeight: 0
    readonly property real floatMinWidth: 320
    readonly property real floatMinHeight: 240
    function clampFloat() {
        floatWidth = Math.max(floatMinWidth, Math.min(floatWidth, width - 2 * Theme.space3))
        floatHeight = Math.max(floatMinHeight, Math.min(floatHeight, height - 2 * Theme.space3))
        floatX = Math.max(0, Math.min(floatX, width - floatWidth))
        floatY = Math.max(0, Math.min(floatY, height - floatHeight))
    }
    function detach() {
        if (floatWidth <= 0) {
            floatWidth = panel.width
            floatHeight = Math.min(panel.height, Math.round(height * 0.78))
        }
        if (floatX < 0) {
            floatX = panel.x - Theme.space6
            floatY = panel.y + Theme.space6
        }
        clampFloat()
        floating = true
    }
    function dock() { floating = false }
    onWidthChanged: if (floating) clampFloat()
    onHeightChanged: if (floating) clampFloat()
    // A pointer gesture of the panel's own is under way: a click elsewhere
    // does not close it.
    readonly property bool gesturing: grab.pressed || titleDrag.pressed || corner.pressed
    // The first press of Remove arms it; the second does it.
    property bool removeArmed: false
    readonly property bool lit: info.bypass === true
    // The faceplate of the plug-in, and whether it is the view chosen. The
    // choice is the panel's and starts again as "faceplate" when it opens.
    readonly property string faceplate: inserts !== null ? inserts.panelFaceplate : ""
    property bool faceChosen: true
    // A faceplate that shows only the essentials keeps the rest closed.
    readonly property bool simple: faceOn && inserts.panelFaceSpec.simple === true
    property bool advancedOpen: false
    readonly property bool faceOn: faceplate !== "" && faceChosen && info.faulted !== true
    // The sections the generic panel lists: all of them, or under a
    // faceplate only the parameters it does not carry.
    readonly property var shownSections: {
        let all = inserts !== null && !banded ? inserts.panelSections : []
        // Under the trim faceplate the section holding the target choice
        // (Target, Mode and the Match knobs) leads: it was last, a scroll
        // below everything else.
        if (trimmed) {
            const lead = inserts.panelTrim.file.slot ?? ""
            const first = [], rest = []
            for (let i = 0; i < all.length; ++i)
                (all[i].params.filter(p => p.key === lead || p.key === "mode").length > 0 ? first : rest).push(all[i])
            all = first.concat(rest)
        }
        if (!faceOn) return all
        if (simple && !advancedOpen) return []
        // The bundle's own enable switch (LV2's "lv2_enabled", a "bypass") is
        // the faceplate's IN or POWER, through the insert's bypass.
        const carried = face.covered.concat(["lv2_enabled", "bypass"])
        const out = []
        for (let i = 0; i < all.length; ++i) {
            const rest = all[i].params.filter(p => carried.indexOf(p.key) < 0)
            if (rest.length > 0) out.push({ name: all[i].name, params: rest })
        }
        return out
    }
    focus: true
    onVisibleChanged: {
        removeArmed = false
        faceChosen = true
        flick.contentY = 0
        if (visible) forceActiveFocus()
        else helpButton.close()
    }
    Connections {
        target: panelRoot.inserts
        function onPanelChanged() { panelRoot.removeArmed = false }
    }
    // Another plug-in, or the other view, starts at its top.
    readonly property string shownSlot: inserts !== null
        ? inserts.panelTrack + ":" + inserts.panelSlot + ":" + faceOn : ""
    onShownSlotChanged: flick.contentY = 0
    Keys.onEscapePressed: (e) => {
        if (panelRoot.inserts === null) return
        panelRoot.inserts.closePanel()
        e.accepted = true
    }
    // Whatever is stacked over the panel in its window.
    OverlayWatch { id: stacked; scope: panelRoot.parent; skip: [panelRoot]; minZ: panelRoot.z + 1 }

    // The engine computes the spectrum only for an editor that is on screen:
    // a hidden or minimised window stops it.
    Binding {
        target: panelRoot.inserts
        property: "graphsVisible"
        when: panelRoot.inserts !== null
        value: panelRoot.visible && panelRoot.inserts !== null && panelRoot.inserts.panelOpen
               && panelRoot.Window.visibility !== Window.Minimized && panelRoot.Window.visibility !== Window.Hidden
    }

    // Behind the panel: a click closes it, the mixer stays visible.
    // Floating, there is no backdrop: a click on the mixer reaches the mixer.
    MouseArea {
        anchors.fill: parent
        enabled: !panelRoot.floating
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: if (!panelRoot.gesturing) panelRoot.inserts.closePanel()
    }

    Rectangle {
        id: panel
        // Docked: dragged by its left edge, remembered, never wider than the window
        // leaves. A faceplate is a rack unit, 900 wide at its design size: it gets
        // the widest panel there is until the handle says otherwise (it scales).
        // Floating: the place and size the operator gave it.
        readonly property real chosenWidth: panelRoot.faceOn
            ? (panelRoot.faceWidth > 0 ? panelRoot.faceWidth : Theme.insertPanelMaxWidth)
            : panelRoot.inserts !== null ? panelRoot.inserts.panelWidth : Theme.insertPanelMinWidth
        readonly property real dockedWidth: Math.min(chosenWidth, parent.width - 2 * Theme.space6)
        width: panelRoot.floating ? panelRoot.floatWidth : dockedWidth
        height: panelRoot.floating ? panelRoot.floatHeight : parent.height - 2 * Theme.space3
        x: panelRoot.floating ? panelRoot.floatX : parent.width - width - Theme.space3
        y: panelRoot.floating ? panelRoot.floatY : Theme.space3
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }  // a click inside does not close it
        // Lifted off the mixer.
        Rectangle {
            visible: panelRoot.floating
            z: -1
            x: 3; y: 5
            width: parent.width; height: parent.height
            radius: parent.radius
            color: Theme.shadow
            opacity: 0.45
        }

        // The edge toward the mixer: a soft shadow, and the handle that sets
        // the panel's width (ADR-0304).
        Item {
            id: edge
            objectName: "insertPanelResize"
            visible: !panelRoot.floating
            anchors { right: parent.left; top: parent.top; bottom: parent.bottom }
            width: 10
            Rectangle {
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                width: 3
                color: grab.containsMouse || grab.pressed ? Theme.accent : Theme.shadow
            }
            MouseArea {
                id: grab
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeHorCursor
                property real startX: 0
                property real startWidth: 0
                onPressed: (m) => {
                    startX = mapToItem(panelRoot, m.x, 0).x
                    startWidth = panel.width
                }
                onDoubleClicked: {
                    if (panelRoot.faceOn) panelRoot.faceWidth = 0
                    else if (panelRoot.inserts !== null) panelRoot.inserts.setPanelWidth(panelRoot.defaultWidth)
                }
                onPositionChanged: (m) => {
                    if (!pressed || panelRoot.inserts === null) return
                    const to = Math.round(startWidth + startX - mapToItem(panelRoot, m.x, 0).x)
                    if (panelRoot.faceOn)
                        panelRoot.faceWidth = Math.max(Theme.insertPanelMinWidth, Math.min(Theme.insertPanelMaxWidth, to))
                    else panelRoot.inserts.setPanelWidth(to)
                }
            }
        }

        // Floating: the corner sets the size, and the panel keeps inside the window.
        Item {
            id: cornerGrip
            objectName: "insertPanelCorner"
            visible: panelRoot.floating
            z: 5
            anchors { right: parent.right; bottom: parent.bottom }
            width: 18; height: 18
            Text {
                anchors { right: parent.right; bottom: parent.bottom; margins: 2 }
                text: "◢"
                color: corner.containsMouse || corner.pressed ? Theme.accent : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            MouseArea {
                id: corner
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeFDiagCursor
                property point start
                property real startW: 0
                property real startH: 0
                onPressed: (m) => {
                    start = mapToItem(panelRoot, m.x, m.y)
                    startW = panelRoot.floatWidth
                    startH = panelRoot.floatHeight
                }
                onPositionChanged: (m) => {
                    if (!pressed) return
                    const p = mapToItem(panelRoot, m.x, m.y)
                    panelRoot.floatWidth = startW + p.x - start.x
                    panelRoot.floatHeight = startH + p.y - start.y
                    panelRoot.clampFloat()
                }
            }
        }

        Column {
            id: head
            // Over the scroll area, so a button's tooltip is not drawn under it.
            z: 2
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space1
            Item {
                width: parent.width
                height: titleText.implicitHeight
                Text {
                    id: titleText
                    objectName: "insertPanelTitle"
                    anchors { left: parent.left; right: helpButton.visible ? helpButton.left : floatButton.left; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: panelRoot.inserts !== null ? panelRoot.inserts.panelTitle : ""
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
                }
                // The title is the handle while floating; a double-click docks it.
                MouseArea {
                    id: titleDrag
                    objectName: "insertPanelDrag"
                    anchors { left: parent.left; right: helpButton.visible ? helpButton.left : floatButton.left; top: parent.top; bottom: parent.bottom }
                    enabled: panelRoot.floating
                    cursorShape: panelRoot.floating ? Qt.SizeAllCursor : Qt.ArrowCursor
                    property point start
                    property real startX: 0
                    property real startY: 0
                    onPressed: (m) => {
                        start = mapToItem(panelRoot, m.x, m.y)
                        startX = panelRoot.floatX
                        startY = panelRoot.floatY
                    }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        const p = mapToItem(panelRoot, m.x, m.y)
                        panelRoot.floatX = startX + p.x - start.x
                        panelRoot.floatY = startY + p.y - start.y
                        panelRoot.clampFloat()
                    }
                    onDoubleClicked: panelRoot.dock()
                }
                PluginHelpButton {
                    id: helpButton
                    anchors { right: floatButton.left; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    plugin: panelRoot.inserts !== null ? panelRoot.inserts.panelNative : ""
                    shell: panelRoot.shell
                }
                SButton {
                    id: floatButton
                    objectName: "insertPanelFloat"
                    anchors { right: doneButton.left; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    text: panelRoot.floating ? "Dock" : "Float"
                    tip: panelRoot.floating ? "Put the panel back on the right edge"
                                            : "Lift the panel off the edge: move it by its title, size it by its corner"
                    implicitHeight: 22
                    onClicked: panelRoot.floating ? panelRoot.dock() : panelRoot.detach()
                }
                SButton {
                    id: doneButton
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    text: "Done"
                    tip: "Close the panel (Esc)"
                    implicitHeight: 22
                    onClicked: panelRoot.inserts.closePanel()
                }
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: panelRoot.inserts !== null ? panelRoot.inserts.panelSubtitle : ""
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Flow {
                objectName: "insertPanelActions"
                width: parent.width
                spacing: Theme.space1
                SButton {
                    objectName: "insertPanelBypass"
                    text: "Bypass"
                    tip: active ? "Bypassed: the signal passes unprocessed. Click to hear the plug-in"
                                : "Pass the signal unprocessed; the settings are kept"
                    implicitHeight: 22
                    active: panelRoot.info.bypass === true
                    activeColour: Theme.bypass
                    onClicked: panelRoot.inserts.toggleBypass(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot)
                }
                // A/B compare: the lit letter is the set that plays. The engine
                // only swaps (B starts as a copy of A); there is no copy A to B
                // yet, so there is no button for it.
                Item { width: Theme.space1; height: 22 }  // sets the compare pair apart
                SButton {
                    objectName: "insertPanelCompareA"
                    text: "A"
                    tip: active ? "Settings A are playing" : "Play settings A"
                    implicitWidth: 28
                    implicitHeight: 22
                    active: panelRoot.inserts !== null && panelRoot.inserts.compareSlot === "A"
                    onClicked: if (!active) panelRoot.inserts.toggleCompare()
                }
                SButton {
                    objectName: "insertPanelCompareB"
                    text: "B"
                    tip: active ? "Settings B are playing" : "Play settings B (starts as a copy of A)"
                    implicitWidth: 28
                    implicitHeight: 22
                    active: panelRoot.inserts !== null && panelRoot.inserts.compareSlot === "B"
                    onClicked: if (!active) panelRoot.inserts.toggleCompare()
                }
                Item { width: Theme.space1; height: 22 }
                SButton {
                    objectName: "insertPanelActive"
                    text: panelRoot.info.active === false ? "Make active" : "Make inactive"
                    tip: panelRoot.info.active === false ? "Load the plug-in again and process with it"
                                                         : "Unload the plug-in but keep its slot and settings"
                    implicitHeight: 22
                    onClicked: panelRoot.inserts.setActive(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot,
                                                           panelRoot.info.active === false)
                }
                // The plug-in's own editor: lit while it is opening or open.
                SButton {
                    objectName: "insertPanelEditor"
                    visible: panelRoot.editor.available === true
                    text: "Editor"
                    tip: active ? "Close the plug-in's own window" : "Open the plug-in's own window"
                    implicitHeight: 22
                    active: panelRoot.editor.state === "open" || panelRoot.editor.state === "opening"
                    onClicked: panelRoot.inserts.toggleEditor()
                }
                // Not lit: a button that is always red is read as a warning
                // that never goes. It asks twice, and the removal is an undo step.
                SButton {
                    objectName: "insertPanelRemove"
                    text: panelRoot.removeArmed ? "Remove? Click again" : "Remove"
                    tip: "Take the plug-in out of the chain (can be undone)"
                    implicitHeight: 22
                    activeColour: Theme.alarm
                    active: panelRoot.removeArmed
                    onClicked: {
                        if (!panelRoot.removeArmed) { panelRoot.removeArmed = true; return }
                        panelRoot.removeArmed = false
                        panelRoot.inserts.remove(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot)
                    }
                }
            }
            RootMapStrip {
                width: parent.width
                rootMap: panelRoot.rootMap
                inserts: panelRoot.inserts
                onMapRequested: (track, slot) => panelRoot.rootMapRequested(track, slot)
            }
            // Faceplate or the plain controls, for a plug-in that has both; and,
            // with the faceplate, the one setting no faceplate carries: quality.
            Row {
                visible: panelRoot.faceplate !== ""
                height: visible ? implicitHeight : 0
                spacing: Theme.space3
                ChoiceSegments {
                    objectName: "insertPanelView"
                    width: 220
                    key: "panelView"
                    labels: ["Faceplate", "Controls"]
                    current: panelRoot.faceChosen ? 0 : 1
                    onPicked: (i) => panelRoot.faceChosen = i === 0
                }
                Text {
                    visible: quality.visible
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Quality"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                ChoiceDropDown {
                    id: quality
                    objectName: "insertPanelQuality"
                    readonly property var spec: (panelRoot.inserts !== null ? panelRoot.inserts.panelParams : [])
                                                .find(p => p.key === "quality")
                    visible: panelRoot.faceOn && spec !== undefined
                    width: 190
                    key: "quality"
                    labels: spec !== undefined ? spec.labels : []
                    current: visible && panelRoot.inserts.panelValues["quality"] !== undefined
                             ? panelRoot.inserts.panelValues["quality"].step : -1
                    popupParent: panel
                    onPicked: (i) => panelRoot.inserts.paramStep("quality", i)
                    onReset: panelRoot.inserts.paramReset("quality")
                }
            }
            // The presets, for a plug-in of ours: a row of its own under Bypass and A/B.
            Item {
                objectName: "insertPanelPresetSlot"
                width: parent.width
                height: presetBar.height
                PresetBar {
                    id: presetBar
                    width: parent.width
                    inserts: panelRoot.inserts
                    shell: panelRoot.shell
                    popupParent: panel
                }
            }

            EditorStatusBanner {
                width: parent.width
                editor: panelRoot.editor
                onDismissed: panelRoot.inserts.dismissEditorBanner()
            }

            // The fault, loud, with what to do about it.
            Rectangle {
                objectName: "insertPanelFault"
                visible: panelRoot.info.faulted === true
                width: parent.width
                height: visible ? faultColumn.implicitHeight + 2 * Theme.space2 : 0
                radius: Theme.radius
                color: Theme.alarmSurface
                border.color: Theme.alarm
                Column {
                    id: faultColumn
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
                    spacing: Theme.space1
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: panelRoot.info.missing === true ? "NOT INSTALLED" : "NOT RUNNING"
                        color: Theme.alarm
                        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
                    }
                    Text {
                        objectName: "insertPanelFaultText"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: panelRoot.info.fault !== undefined ? panelRoot.info.fault : ""
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Row {
                        spacing: Theme.space1
                        SButton {
                            text: "Retry"
                            implicitHeight: 22
                            available: panelRoot.shell.implemented("plugin.retry")
                            onClicked: panelRoot.shell.invoke("plugin.retry", panelRoot.inserts.panelTrack)
                        }
                        SButton {
                            text: "Make inactive"
                            implicitHeight: 22
                            onClicked: panelRoot.inserts.setActive(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot, false)
                        }
                    }
                }
            }
        }

        // Faceplate and controls scroll together: a tall unit over a short
        // screen must not leave the controls no room, or push itself off.
        Item {
        id: scrollArea
        readonly property Flickable view: flick
        anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: parent.bottom
                  margins: Theme.space4; topMargin: Theme.space3 }
        clip: true
        // Where the controls start, under the faceplate and the rule.
        readonly property real controlsTop: rule.y + rule.height + Theme.space3

        // The levels keep their column whether or not data arrives, so the
        // controls never shift when the first frame does.
        PluginLevelMeters {
            id: levels
            objectName: "pluginLevelMeters"
            z: 1
            anchors.right: parent.right
            // Beside the controls, and held at the top once the faceplate is past.
            y: Math.max(0, scrollArea.controlsTop - flick.contentY)
            visible: groups.length > 0
            meters: telemetry.meters
            values: panelRoot.inserts !== null ? panelRoot.inserts.panelMeterValues : ({})
            live: telemetry.anyValid && panelRoot.info.faulted !== true
            meterHeight: Math.max(110, Math.min(220, scrollArea.height - chrome))
        }

        Flickable {
            id: flick
            objectName: "insertPanelFlick"
            anchors.fill: parent
            contentWidth: width
            contentHeight: body.height
            boundsBehavior: Flickable.StopAtBounds
            onContentHeightChanged: returnToBounds()
            readonly property real controlsWidth: width - (levels.visible ? levels.width + Theme.space3 : 0)
            // The controls lead; the graphs follow them. Only a running plug-in
            // with data to draw puts its graphs first (an EQ's nodes are
            // dragged there), so a fault shows its reason and the controls,
            // and no plot is drawn for nothing.
            Item {
                id: body
                width: flick.width
                height: scrollArea.controlsTop
                        + Math.max(params.height + telemetry.height + (telemetry.height > 0 ? Theme.space3 : 0),
                                   levels.visible ? levels.height : 0)
                // The faceplate, across the panel; bypassed, it dims as the controls do.
                FaceplateView {
                    id: face
                    width: body.width
                    maxHeight: flick.height
                    visible: panelRoot.faceOn
                    inserts: panelRoot.inserts
                    kind: panelRoot.faceOn ? panelRoot.faceplate : ""
                    shell: panelRoot.shell
                    wheelEnabled: !panelRoot.overlayOpen
                    selectedBand: telemetry.selectedBand
                    onBandPicked: (n) => telemetry.selectedBand = n
                    drumKitAvailable: panelRoot.drumKitAvailable
                    onDrumKitRequested: panelRoot.drumKitRequested(panelRoot.inserts.panelTrack,
                                                                       panelRoot.inserts.panelSlot)
                    opacity: panelRoot.lit ? 0.75 : 1
                }
                Rectangle {
                    id: rule
                    y: face.height > 0 ? face.height + Theme.space3 : 0
                    width: body.width
                    height: 1
                    color: Theme.borderSubtle
                }
                InsertTelemetry {
                    id: telemetry
                    inserts: panelRoot.inserts
                    groupedIds: levels.groupedIds
                    width: flick.controlsWidth
                    y: scrollArea.controlsTop
                       + (telemetry.anyData && panelRoot.info.faulted !== true ? 0 : params.height + Theme.space3)
                }
                Column {
                    id: params
                    objectName: "insertPanelParams"
                    width: flick.controlsWidth
                    y: scrollArea.controlsTop
                       + (telemetry.anyData && panelRoot.info.faulted !== true ? telemetry.height + Theme.space3 : 0)
                    // Visible but not reachable while the plug-in is not running.
                    enabled: panelRoot.info.faulted !== true
                    // Bypassed: still adjustable (the set is kept), but visibly
                    // not what is heard.
                    opacity: !enabled ? 0.45 : panelRoot.lit ? 0.6 : 1
                    spacing: Theme.space2
                    Text {
                        visible: text.length > 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: panelRoot.inserts !== null ? panelRoot.inserts.panelNote : ""
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    // A plug-in that declares a band layout gets the banded view
                    // (ADR-0308) in place of the generic sections.
                    Loader {
                        objectName: "insertBandPanel"
                        active: panelRoot.banded
                        visible: active
                        // No explicit size on the Loader: it takes the item's, and the
                        // item takes the width here. A Loader height bound to item.height
                        // is a loop that left the Column at height 0 and the controls
                        // outside its box deaf to the pointer.
                        sourceComponent: BandPanel {
                            width: params.width
                            inserts: panelRoot.inserts
                            popupParent: panel
                        }
                    }
                    // A plug-in that declares a trim layout (ADR-0345) gets the
                    // trim faceplate above its generic sections.
                    Loader {
                        objectName: "insertTrimPanel"
                        active: panelRoot.trimmed
                        visible: active
                        sourceComponent: TrimPanel {
                            width: params.width
                            inserts: panelRoot.inserts
                            advanced: !panelRoot.simple || panelRoot.advancedOpen
                        }
                    }
                    // Sonora's amp and cabinet choose their capture or response
                    // from the shared tone library here (docs/user/tone-library.md).
                    Loader {
                        id: libraryHost
                        objectName: "insertLibraryHost"
                        readonly property var pickerCtl: typeof toneSlotPicker !== "undefined" ? toneSlotPicker : null
                        active: pickerCtl !== null && pickerCtl.view.visible === true
                        visible: active
                        sourceComponent: InsertLibraryPicker {
                            width: params.width
                            ctl: libraryHost.pickerCtl
                        }
                    }
                    // The amp's second list: its cabinet's response.
                    Loader {
                        id: cabLibraryHost
                        objectName: "insertCabLibraryHost"
                        readonly property var pickerCtl: typeof toneCabPicker !== "undefined" ? toneCabPicker : null
                        // Only while the file is what plays: "cab_box" at own, on a
                        // head or with HEAD off.
                        readonly property var now: panelRoot.inserts !== null ? panelRoot.inserts.panelValues : ({})
                        readonly property bool fileHeard: now.cab_box !== undefined && now.cab_box.step === 1
                            && ((now.voice !== undefined && now.voice.step >= 5)
                                || (now.head_on !== undefined && now.head_on.step === 0))
                        active: pickerCtl !== null && pickerCtl.view.visible === true && fileHeard
                        visible: active
                        sourceComponent: InsertLibraryPicker {
                            width: params.width
                            ctl: cabLibraryHost.pickerCtl
                        }
                    }
                    SButton {
                        objectName: "insertAdvanced"
                        visible: panelRoot.simple
                        width: 130
                        text: panelRoot.advancedOpen ? "HIDE ADVANCED" : "ADVANCED"
                        active: panelRoot.advancedOpen
                        onClicked: panelRoot.advancedOpen = !panelRoot.advancedOpen
                        Accessible.role: Accessible.Button
                        Accessible.name: "Advanced controls"
                    }
                    Repeater {
                        model: panelRoot.shownSections
                        InsertParamSection {
                            inserts: panelRoot.inserts
                            popupParent: panel
                            shell: panelRoot.shell
                            wheelEnabled: !panelRoot.overlayOpen
                            width: params.width
                        }
                    }
                }
            }
        }
        }
        // In the margin, so the panel keeps its width: says there is more below.
        StripScrollBar {
            flick: scrollArea.view
            vertical: true
            thumbName: "insertPanelScrollBar"
            width: Theme.space3
            anchors { left: scrollArea.right; top: scrollArea.top; bottom: scrollArea.bottom }
        }
    }
}
