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
// default.
//
// What the plugin publishes is drawn above the controls: the curves
// (an EQ's response, a compressor's transfer curve) and the meters (gain
// reduction, input and output level), from the telemetry the engine
// forwards. A meter or curve with nothing behind it says so rather than
// drawing zero, which would read as silence. The header carries bypass and
// A/B compare: B starts as a copy of A, and each toggle plays the other set
// as one undoable gesture. Presets are not here: the engine's preset store
// has no interface message yet.
//
// A faulted insert shows the engine's reason at the top with what can be
// done about it: retry the chain, take the insert out of it, or remove it.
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
    readonly property var info: inserts !== null ? inserts.panelSlotInfo : ({})
    readonly property var editor: inserts !== null ? inserts.panelEditor : ({})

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
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: panelRoot.inserts.closePanel()
    }

    Rectangle {
        id: panel
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: Theme.space3 }
        width: Math.min(456, parent.width - 2 * Theme.space6)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }  // a click inside does not close it

        // A soft edge toward the mixer.
        Rectangle {
            anchors { right: parent.left; top: parent.top; bottom: parent.bottom }
            width: 3
            color: Theme.shadow
        }

        Column {
            id: head
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space1
            Item {
                width: parent.width
                height: titleText.implicitHeight
                Text {
                    id: titleText
                    objectName: "insertPanelTitle"
                    anchors { left: parent.left; right: doneButton.left; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: panelRoot.inserts !== null ? panelRoot.inserts.panelTitle : ""
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
                }
                SButton {
                    id: doneButton
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    text: "Done"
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
            Row {
                spacing: Theme.space1
                topPadding: Theme.space1
                SButton {
                    objectName: "insertPanelBypass"
                    text: "Bypass"
                    implicitHeight: 22
                    active: panelRoot.info.bypass === true
                    activeColour: Theme.bypass
                    onClicked: panelRoot.inserts.toggleBypass(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot)
                }
                // A/B compare: the lit state is the second set.
                SButton {
                    objectName: "insertPanelCompare"
                    text: "A/B  " + (panelRoot.inserts !== null ? panelRoot.inserts.compareSlot : "A")
                    implicitHeight: 22
                    active: panelRoot.inserts !== null && panelRoot.inserts.compareSlot === "B"
                    onClicked: panelRoot.inserts.toggleCompare()
                }
                SButton {
                    text: panelRoot.info.active === false ? "Make active" : "Make inactive"
                    implicitHeight: 22
                    onClicked: panelRoot.inserts.setActive(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot,
                                                           panelRoot.info.active === false)
                }
                // The plug-in's own editor: lit while it is opening or open.
                SButton {
                    objectName: "insertPanelEditor"
                    visible: panelRoot.editor.available === true
                    text: "Editor"
                    implicitHeight: 22
                    active: panelRoot.editor.state === "open" || panelRoot.editor.state === "opening"
                    onClicked: panelRoot.inserts.toggleEditor()
                }
                // Destructive, so apart from Editor and in the danger colour.
                Item { width: Theme.space4; height: 1 }
                SButton {
                    objectName: "insertPanelRemove"
                    text: "Remove"
                    implicitHeight: 22
                    activeColour: Theme.alarm
                    active: true
                    onClicked: panelRoot.inserts.remove(panelRoot.inserts.panelTrack, panelRoot.inserts.panelSlot)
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

        Rectangle {
            id: rule
            anchors { left: parent.left; right: parent.right; top: head.bottom; topMargin: Theme.space3 }
            height: 1
            color: Theme.borderSubtle
        }

        // What the plugin publishes, above the controls and not scrolled
        // away with them: its curves, then its meters.
        Column {
            id: telemetry
            objectName: "insertPanelTelemetry"
            anchors { left: parent.left; right: parent.right; top: rule.bottom
                      leftMargin: Theme.space4; rightMargin: Theme.space4; topMargin: Theme.space3 }
            spacing: Theme.space1
            readonly property var meters: panelRoot.inserts !== null ? panelRoot.inserts.panelMeters : []
            readonly property var curves: panelRoot.inserts !== null ? panelRoot.inserts.panelCurves : []
            readonly property string tstate: panelRoot.inserts !== null ? panelRoot.inserts.telemetryState : "none"
            readonly property bool anyValid: meters.some(m => (panelRoot.inserts.panelMeterValues[m.id] ?? ({})).valid === true)
            visible: meters.length > 0 || curves.length > 0
            height: visible ? implicitHeight : 0
            readonly property string graphKind: panelRoot.inserts !== null ? panelRoot.inserts.panelGraphKind : "none"
            readonly property var graphNodes: panelRoot.inserts !== null ? panelRoot.inserts.panelNodes : []
            readonly property var graphThr: panelRoot.inserts !== null ? panelRoot.inserts.panelThreshold : ({})
            readonly property var graph: panelRoot.inserts !== null ? panelRoot.inserts.panelGraphData : ({})
            readonly property string graphAux: panelRoot.inserts !== null ? panelRoot.inserts.panelGraphAux : ""
            readonly property var graphAuxCurve: graphAux !== "" && panelRoot.inserts.panelCurveData[graphAux] !== undefined
                                                 ? panelRoot.inserts.panelCurveData[graphAux] : []
            readonly property var graphCurve: graphKind !== "none" && panelRoot.inserts.panelCurveData[panelRoot.inserts.panelGraphCurve] !== undefined
                                              ? panelRoot.inserts.panelCurveData[panelRoot.inserts.panelGraphCurve] : []

            // The shared response graphs (ADR-0272): they replace the plain
            // curve of the same plugin and the gain reduction bar.
            FrequencyResponseView {
                objectName: "frequencyResponse"
                visible: telemetry.graphKind === "frequency"
                width: telemetry.width
                height: visible ? Math.max(160, Math.min(240, Math.round(width * 0.43))) : 0
                curve: telemetry.graphCurve
                nodes: telemetry.graphNodes
                spectrumPre: telemetry.graph.spectrumPre !== undefined ? telemetry.graph.spectrumPre : []
                spectrumPost: telemetry.graph.spectrumPost !== undefined ? telemetry.graph.spectrumPost : []
                emptyText: telemetry.tstate === "stopped" ? "the plugin stopped publishing" : "waiting for the plugin"
                onNodeMoved: (n, hz, db) => panelRoot.inserts.graphNodeMove(n, hz, db)
                onNodeReleased: panelRoot.inserts.graphNodeEnd()
                onNodeWheel: (n, steps) => panelRoot.inserts.graphNodeWheel(n, steps)
                onNodeToggled: (n) => panelRoot.inserts.graphNodeToggle(n)
                onNodeReset: (n) => panelRoot.inserts.graphNodeReset(n)
            }
            Row {
                objectName: "dynamicsGraphs"
                visible: telemetry.graphKind === "transfer"
                spacing: 8
                TransferCurveView {
                    objectName: "transferCurve"
                    curve: telemetry.graphCurve
                    live: telemetry.graph.live === true
                    hasLevel: telemetry.graph.hasIn === true && telemetry.graph.hasOut === true
                    inDb: telemetry.graph.in !== undefined ? telemetry.graph.in : -60
                    outDb: telemetry.graph.out !== undefined ? telemetry.graph.out : -60
                    thresholdAvailable: telemetry.graphThr.available === true
                    threshold: telemetry.graphThr.value !== undefined ? telemetry.graphThr.value : -20
                    thresholdMin: telemetry.graphThr.min !== undefined ? telemetry.graphThr.min : -60
                    thresholdMax: telemetry.graphThr.max !== undefined ? telemetry.graphThr.max : 0
                    kneeAvailable: telemetry.graphThr.kneeAvailable === true
                    knee: telemetry.graphThr.knee !== undefined ? telemetry.graphThr.knee : 0
                    emptyText: telemetry.tstate === "stopped" ? "the plugin stopped publishing" : "waiting for the plugin"
                    onThresholdMoved: (db, fine) => panelRoot.inserts.graphThresholdMove(db, fine)
                    onThresholdReleased: panelRoot.inserts.graphNodeEnd()
                }
                GainReductionMeter {
                    objectName: "grMeter"
                    visible: telemetry.graph.hasGr === true
                    valid: visible
                    value: telemetry.graph.gr !== undefined ? telemetry.graph.gr : 0
                }
            }
            // Slice D (ADR-0272): harmonics beside a transfer curve, the LFO
            // shape of a modulation plugin, a delay's echoes.
            InsertShapeGraphs {
                objectName: "shapeGraphs"
                width: telemetry.width
                kind: telemetry.graphKind
                curve: telemetry.graphCurve
                auxId: telemetry.graphAux
                auxCurve: telemetry.graphAuxCurve
                graph: telemetry.graph
                tstate: telemetry.tstate
            }
            Item {
                visible: telemetry.graphKind === "transfer" && telemetry.graph.hasGr === true
                width: telemetry.width
                height: visible ? 72 : 0
                GainReductionHistory {
                    objectName: "grHistory"
                    anchors.right: parent.right
                    history: telemetry.graph.grHistory !== undefined ? telemetry.graph.grHistory : []
                }
            }
            Repeater {
                model: telemetry.curves
                CurveView {
                    required property var modelData
                    objectName: "curve_" + modelData.id
                    visible: telemetry.graphKind === "none" || (modelData.id !== (panelRoot.inserts !== null ? panelRoot.inserts.panelGraphCurve : "") && modelData.id !== telemetry.graphAux)
                    width: telemetry.width
                    title: modelData.name
                    xUnit: modelData.xUnit
                    yUnit: modelData.yUnit
                    xLog: modelData.xLog
                    xMin: modelData.xMin
                    xMax: modelData.xMax
                    yMin: modelData.yMin
                    yMax: modelData.yMax
                    emptyText: telemetry.tstate === "stopped" ? "the plugin stopped publishing" : "waiting for the plugin"
                    points: panelRoot.inserts.panelCurveData[modelData.id] !== undefined
                            ? panelRoot.inserts.panelCurveData[modelData.id] : []
                }
            }
            Repeater {
                model: telemetry.meters
                MeterBar {
                    required property var modelData
                    objectName: "meter_" + modelData.id
                    width: telemetry.width
                    label: modelData.kind === "gain_reduction" ? "GR" : modelData.kind === "input" ? "IN"
                           : modelData.kind === "output" ? "OUT" : modelData.name
                    kind: modelData.kind
                    readonly property var now: panelRoot.inserts.panelMeterValues[modelData.id] !== undefined
                                               ? panelRoot.inserts.panelMeterValues[modelData.id] : ({ valid: false })
                    valid: now.valid === true
                    // Three bars all saying "no data" are one line instead; the
                    // bars return with the first value.
                    // The LFO's phase is the dot of the shape graph, not a bar.
                    visible: telemetry.anyValid && !(telemetry.graphKind === "transfer" && modelData.kind === "gain_reduction")
                             && !(telemetry.graphKind === "shape" && modelData.id === "phase")
                    fraction: now.valid === true ? now.fraction : 0
                    valueText: now.valid === true ? now.text : ""
                }
            }
            Text {
                objectName: "insertPanelNoData"
                visible: telemetry.meters.length > 0 && !telemetry.anyValid
                width: parent.width
                elide: Text.ElideRight
                text: "Meters: no data yet"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                visible: telemetry.tstate === "stopped" || telemetry.tstate === "waiting"
                width: parent.width
                wrapMode: Text.Wrap
                text: telemetry.tstate === "stopped" ? "Meter data stopped: the plugin is no longer publishing."
                                                    : "Waiting for the plugin's meter data."
                color: telemetry.tstate === "stopped" ? Theme.caution : Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }

        Flickable {
            id: flick
            anchors { left: parent.left; right: parent.right; top: telemetry.bottom; bottom: parent.bottom
                      margins: Theme.space4; topMargin: Theme.space3 }
            clip: true
            contentHeight: params.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: params
                width: flick.width
                spacing: Theme.space2
                // As many knob cells as fit, sharing the width evenly.
                readonly property int columns: Math.max(1, Math.floor(width / 84))
                readonly property real cell: Math.floor(width / columns)
                Text {
                    visible: text.length > 0
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: panelRoot.inserts !== null ? panelRoot.inserts.panelNote : ""
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Repeater {
                    model: panelRoot.inserts !== null ? panelRoot.inserts.panelSections : []
                    Column {
                        id: section
                        required property var modelData
                        objectName: "section_" + modelData.name
                        width: params.width
                        spacing: 0
                        Text {
                            visible: section.modelData.name.length > 0
                            width: parent.width
                            height: visible ? implicitHeight + Theme.space1 : 0
                            text: section.modelData.name.toUpperCase()
                            color: Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
                        }
                        Rectangle {
                            visible: section.modelData.name.length > 0
                            width: parent.width
                            height: visible ? 1 : 0
                            color: Theme.borderSubtle
                        }
                        Flow {
                            id: grid
                            width: params.width
                            spacing: 0
                            Repeater {
                                model: section.modelData.params
                                Item {
                                    id: paramCell
                                    required property var modelData
                                    objectName: "param_" + modelData.key
                                    readonly property string control: modelData.control
                                    readonly property bool row: control === "choices"
                                    readonly property var now: panelRoot.inserts !== null
                                                               && panelRoot.inserts.panelValues[modelData.key] !== undefined
                                                               ? panelRoot.inserts.panelValues[modelData.key]
                                                               : ({ text: "", position: 0, step: -1 })
                                    width: row ? grid.width : params.cell
                                    height: row ? 36 : 108

                                    Text {
                                        id: cellName
                                        visible: !paramCell.row
                                        anchors { top: parent.top; topMargin: Theme.space1; horizontalCenter: parent.horizontalCenter }
                                        width: parent.width - Theme.space1
                                        horizontalAlignment: Text.AlignHCenter
                                        elide: Text.ElideRight
                                        text: paramCell.modelData.name
                                        color: Theme.textSecondary
                                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                                    }

                                    Knob {
                                        objectName: "knob_" + paramCell.modelData.key
                                        visible: paramCell.control === "knob"
                                        anchors { top: cellName.bottom; topMargin: 6; horizontalCenter: parent.horizontalCenter }
                                        position: paramCell.now.position
                                        origin: paramCell.modelData.origin
                                        defaultPosition: paramCell.modelData.defaultPosition
                                        laneActive: paramCell.modelData.automated === true
                                        onBegin: panelRoot.inserts.paramBegin()
                                        onMoved: (p) => panelRoot.inserts.paramPosition(paramCell.modelData.key, p)
                                        onEnd: panelRoot.inserts.paramEnd()
                                        onReset: panelRoot.inserts.paramReset(paramCell.modelData.key)
                                    }

                                    Fader {
                                        objectName: "fader_" + paramCell.modelData.key
                                        visible: paramCell.control === "fader"
                                        anchors { top: cellName.bottom; topMargin: 0; horizontalCenter: parent.horizontalCenter }
                                        travel: 56
                                        position: paramCell.now.position
                                        origin: paramCell.modelData.origin
                                        defaultPosition: paramCell.modelData.defaultPosition
                                        onBegin: panelRoot.inserts.paramBegin()
                                        onMoved: (p) => panelRoot.inserts.paramPosition(paramCell.modelData.key, p)
                                        onEnd: panelRoot.inserts.paramEnd()
                                        onReset: panelRoot.inserts.paramReset(paramCell.modelData.key)
                                    }

                                    // A switch: lit when on, a click flips it.
                                    SButton {
                                        objectName: "toggle_" + paramCell.modelData.key
                                        visible: paramCell.control === "toggle"
                                        anchors { verticalCenter: parent.verticalCenter; verticalCenterOffset: 4
                                                  horizontalCenter: parent.horizontalCenter }
                                        implicitWidth: Math.max(52, implicitHeight)
                                        implicitHeight: 26
                                        text: paramCell.now.text
                                        active: paramCell.now.step === 1
                                        onClicked: (m) => {
                                            if (m.modifiers & Qt.AltModifier)
                                                panelRoot.inserts.paramReset(paramCell.modelData.key)
                                            else
                                                panelRoot.inserts.paramStep(paramCell.modelData.key, paramCell.now.step === 1 ? 0 : 1)
                                        }
                                    }

                                    // The value, with its unit, under a knob or a fader.
                                    Text {
                                        visible: paramCell.control === "knob" || paramCell.control === "fader"
                                        anchors { bottom: parent.bottom; bottomMargin: Theme.space1; horizontalCenter: parent.horizontalCenter }
                                        width: parent.width - Theme.space1
                                        horizontalAlignment: Text.AlignHCenter
                                        elide: Text.ElideRight
                                        text: paramCell.now.text
                                        color: Theme.text
                                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                                    }

                                    // A few choices: all of them in view, one lit.
                                    Text {
                                        id: rowName
                                        visible: paramCell.row
                                        anchors { left: parent.left; leftMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                                        width: 104
                                        elide: Text.ElideRight
                                        text: paramCell.modelData.name
                                        color: Theme.textSecondary
                                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                                    }
                                    Flow {
                                        visible: paramCell.row
                                        anchors { left: rowName.right; leftMargin: Theme.space2; right: parent.right
                                                  verticalCenter: parent.verticalCenter }
                                        spacing: 2
                                        Repeater {
                                            model: paramCell.row ? paramCell.modelData.labels : []
                                            SButton {
                                                required property int index
                                                required property string modelData
                                                objectName: "choice_" + paramCell.modelData.key + "_" + index
                                                text: modelData
                                                implicitHeight: 24
                                                fontPx: Theme.textCaption
                                                active: paramCell.now.step === index
                                                onClicked: (m) => {
                                                    if (m.modifiers & Qt.AltModifier)
                                                        panelRoot.inserts.paramReset(paramCell.modelData.key)
                                                    else
                                                        panelRoot.inserts.paramStep(paramCell.modelData.key, index)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
