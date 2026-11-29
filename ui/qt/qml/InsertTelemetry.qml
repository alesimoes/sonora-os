// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a plug-in publishes, drawn by the insert panel: its graphs, each in a
// GraphFrame with a title and named axes, then its meters. A graph or meter
// with no data takes no space; one line says what is missing, so the panel
// never shows a big empty plot (an empty plot and a meter at zero both read as
// silence, and the operator would trust them).
import QtQuick
import Sonora

Column {
    id: telemetry
    objectName: "insertPanelTelemetry"
    property InsertModel inserts: null
    spacing: Theme.space2

    readonly property var meters: inserts !== null ? inserts.panelMeters : []
    readonly property var curves: inserts !== null ? inserts.panelCurves : []
    readonly property string tstate: inserts !== null ? inserts.telemetryState : "none"
    readonly property bool anyValid: meters.some(m => (inserts.panelMeterValues[m.id] ?? ({})).valid === true)
    readonly property string graphKind: inserts !== null ? inserts.panelGraphKind : "none"
    readonly property var graphNodes: inserts !== null ? inserts.panelNodes : []
    readonly property var graphThr: inserts !== null ? inserts.panelThreshold : ({})
    readonly property var graph: inserts !== null ? inserts.panelGraphData : ({})
    readonly property string graphAux: inserts !== null ? inserts.panelGraphAux : ""
    readonly property var graphAuxCurve: graphAux !== "" && inserts.panelCurveData[graphAux] !== undefined
                                         ? inserts.panelCurveData[graphAux] : []
    readonly property var graphCurve: graphKind !== "none" && inserts.panelCurveData[inserts.panelGraphCurve] !== undefined
                                      ? inserts.panelCurveData[inserts.panelGraphCurve] : []
    readonly property bool hasCurve: graphCurve.length > 1
    readonly property bool hasHarmonics: graphKind === "transfer" && graphAux !== "" && graphAuxCurve.length >= 7
    readonly property bool hasHistory: graph.hasGr === true && graph.grHistory !== undefined && graph.grHistory.length > 0
    readonly property bool plainCurveData: curves.some(c => (inserts.panelCurveData[c.id] ?? []).length > 1)
    // True when anything at all is drawn: the panel puts the graphs above the
    // controls only then.
    readonly property bool anyData: anyValid || plainCurveData || hasCurve
    readonly property string emptyReason: tstate === "stopped" ? "the plug-in stopped publishing" : "waiting for the plug-in"

    // Ids the panel's fixed level column already draws (PluginLevelMeters).
    property var groupedIds: []
    // Only what the plug-in declares is drawn here: with nothing to draw (its
    // level meters live in the panel's own column) not even the hint stays.
    visible: curves.length > 0 || meters.some(m => groupedIds.indexOf(m.id) < 0)
    height: visible ? implicitHeight : 0

    GraphFrame {
        objectName: "frequencyFrame"
        visible: telemetry.graphKind === "frequency" && hasData
        hasData: telemetry.hasCurve
        width: telemetry.width
        title: "FREQUENCY RESPONSE"
        xAxis: "frequency (Hz, log)"
        yAxis: "gain (dB)"
        note: "shaded: spectrum before and after"
        FrequencyResponseView {
            objectName: "frequencyResponse"
            visible: telemetry.graphKind === "frequency"
            width: parent.width
            height: visible ? Math.max(160, Math.min(240, Math.round(width * 0.43))) : 0
            curve: telemetry.graphCurve
            nodes: telemetry.graphNodes
            spectrumPre: telemetry.graph.spectrumPre !== undefined ? telemetry.graph.spectrumPre : []
            spectrumPost: telemetry.graph.spectrumPost !== undefined ? telemetry.graph.spectrumPost : []
            emptyText: telemetry.emptyReason
            onNodeMoved: (n, hz, db) => telemetry.inserts.graphNodeMove(n, hz, db)
            onNodeReleased: telemetry.inserts.graphNodeEnd()
            onNodeWheel: (n, steps) => telemetry.inserts.graphNodeWheel(n, steps)
            onNodeToggled: (n) => telemetry.inserts.graphNodeToggle(n)
            onNodeReset: (n) => telemetry.inserts.graphNodeReset(n)
        }
    }
    GraphFrame {
        objectName: "transferFrame"
        visible: telemetry.graphKind === "transfer" && hasData
        hasData: telemetry.hasCurve
        width: telemetry.width
        title: "TRANSFER CURVE"
        xAxis: "input level (dB)"
        yAxis: "output level (dB)"
        note: "bar: gain reduction (dB)"
        Row {
            objectName: "dynamicsGraphs"
            spacing: 8
            TransferCurveView {
                objectName: "transferCurve"
                visible: telemetry.graphKind === "transfer"
                height: visible ? implicitHeight : 0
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
                emptyText: telemetry.emptyReason
                onThresholdMoved: (db, fine) => telemetry.inserts.graphThresholdMove(db, fine)
                onThresholdReleased: telemetry.inserts.graphNodeEnd()
            }
            GainReductionMeter {
                objectName: "grMeter"
                visible: telemetry.graph.hasGr === true
                height: visible ? implicitHeight : 0
                valid: visible
                value: telemetry.graph.gr !== undefined ? telemetry.graph.gr : 0
            }
        }
    }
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
    GraphFrame {
        objectName: "grHistoryFrame"
        visible: telemetry.graphKind === "transfer" && hasData
        hasData: telemetry.hasHistory
        width: telemetry.width
        title: "GAIN REDUCTION, LAST 4 S"
        xAxis: "time (newest at the right)"
        yAxis: "gain reduction (dB, 0 to 24)"
        GainReductionHistory {
            objectName: "grHistory"
            // As wide as the graph above it: four seconds read better long.
            width: parent.width
            height: visible ? implicitHeight : 0
            history: telemetry.graph.grHistory !== undefined ? telemetry.graph.grHistory : []
        }
    }
    Repeater {
        model: telemetry.curves
        CurveView {
            required property var modelData
            readonly property var pts: telemetry.inserts.panelCurveData[modelData.id] !== undefined
                                       ? telemetry.inserts.panelCurveData[modelData.id] : []
            objectName: "curve_" + modelData.id
            visible: pts.length > 1 && (telemetry.graphKind === "none"
                     || (modelData.id !== telemetry.inserts.panelGraphCurve && modelData.id !== telemetry.graphAux))
            width: telemetry.width
            height: visible ? implicitHeight : 0
            title: modelData.name
            xUnit: modelData.xUnit
            yUnit: modelData.yUnit
            xLog: modelData.xLog
            xMin: modelData.xMin
            xMax: modelData.xMax
            yMin: modelData.yMin
            yMax: modelData.yMax
            emptyText: telemetry.emptyReason
            points: pts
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
            readonly property var now: telemetry.inserts.panelMeterValues[modelData.id] !== undefined
                                       ? telemetry.inserts.panelMeterValues[modelData.id] : ({ valid: false })
            valid: now.valid === true
            // The LFO's phase is the dot of the shape graph, not a bar; the
            // gain reduction of a transfer curve is its bar.
            visible: telemetry.anyValid && telemetry.groupedIds.indexOf(modelData.id) < 0
                     && !(telemetry.graphKind === "transfer" && modelData.kind === "gain_reduction")
                     && !(telemetry.graphKind === "shape" && modelData.id === "phase")
            height: visible ? implicitHeight : 0
            fraction: now.valid === true ? now.fraction : 0
            valueText: now.valid === true ? now.text : ""
        }
    }
    // The one line that stands in for every empty graph and meter. Its box
    // keeps two lines whatever the state, so the panel below does not jump
    // when it flips between live, waiting and stopped.
    Item {
        width: parent.width
        height: Math.ceil(Theme.textSmall * 2.6)
        Text {
            objectName: "insertPanelNoData"
            visible: !telemetry.anyData || telemetry.tstate === "stopped"
            width: parent.width
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            maximumLineCount: 2
            text: telemetry.tstate === "stopped"
                  ? "Graphs and meters paused: no data from the plug-in for 1 s. Nothing is published while audio is not running."
                  : "Graphs and meters appear when the plug-in publishes data (waiting for it)."
            color: telemetry.tstate === "stopped" ? Theme.caution : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
