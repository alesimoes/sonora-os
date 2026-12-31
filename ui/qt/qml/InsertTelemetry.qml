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
    // The band picked on the frequency response, 0 none.
    property alias selectedBand: response.selected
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
    // A model with nothing to draw for this setup publishes every point at
    // -200 dB (AS Amp away from its heads): no graph, not an empty one.
    function drawn(points) { return points.length > 1 && points.some(y => y > -199) }
    readonly property bool hasCurve: drawn(graphCurve)
    readonly property bool hasHarmonics: graphKind === "transfer" && graphAux !== "" && graphAuxCurve.length >= 7
    readonly property bool hasHistory: graph.hasGr === true && graph.grHistory !== undefined && graph.grHistory.length > 0
    readonly property bool plainCurveData: curves.some(c => drawn(inserts.panelCurveData[c.id] ?? []))
    // True when anything at all is drawn: the panel puts the graphs above the
    // controls only then.
    readonly property bool anyData: anyValid || plainCurveData || hasCurve
    // Published, and there is nothing to draw: the "waiting" line would be wrong.
    readonly property bool nothingToDraw: !anyData && tstate === "live"
                                          && curves.some(c => (inserts.panelCurveData[c.id] ?? []).length > 1)
    readonly property string emptyReason: tstate === "stopped" ? "the plug-in stopped publishing" : "waiting for the plug-in"

    // What a meter bar is called, and the width of the longest such name
    // (within reason): every bar gets it, so none is cut and all line up.
    function meterLabel(m) {
        return m.kind === "gain_reduction" ? "GR" : m.kind === "input" ? "IN" : m.kind === "output" ? "OUT" : m.name
    }
    FontMetrics {
        id: labelMetrics
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
    }
    readonly property real meterLabelWidth: {
        let widest = 24
        for (let i = 0; i < meters.length; ++i)
            widest = Math.max(widest, Math.ceil(labelMetrics.advanceWidth(meterLabel(meters[i]))) + 2)
        return Math.min(112, widest)
    }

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
            id: response
            objectName: "frequencyResponse"
            visible: telemetry.graphKind === "frequency"
            // As tall as the widest gain of any band: at a fixed 18 dB a band that
            // goes to 24 could not be dragged, or seen, over its last 6 dB.
            dbRange: {
                let most = 18
                for (const b of telemetry.graphNodes) if (b.hasGain) most = Math.max(most, b.gMax, -b.gMin)
                return Math.ceil(most / 6) * 6
            }
            width: parent.width
            height: visible ? Math.max(160, Math.min(240, Math.round(width * 0.43))) : 0
            curve: telemetry.graphCurve
            nodes: telemetry.graphNodes
            spectrumPre: telemetry.graph.spectrumPre !== undefined ? telemetry.graph.spectrumPre : []
            spectrumPost: telemetry.graph.spectrumPost !== undefined ? telemetry.graph.spectrumPost : []
            emptyText: telemetry.emptyReason
            meterValues: telemetry.inserts !== null ? telemetry.inserts.panelMeterValues : ({})
            onNodeMoved: (n, hz, db) => telemetry.inserts.graphNodeMove(n, hz, db)
            onNodeReleased: telemetry.inserts.graphNodeEnd()
            onNodeWheel: (n, steps) => telemetry.inserts.graphNodeWheel(n, steps)
            onNodeToggled: (n) => telemetry.inserts.graphNodeToggle(n)
            onNodeReset: (n) => telemetry.inserts.graphNodeReset(n)
        }
        // A key per band, in its node's colour: a click picks the band (its node comes
        // to the front, so one lying under another is reachable), a double-click
        // switches it in or out. It names every band, the filters too.
        Flow {
            id: bandKeys
            objectName: "frequencyBandKeys"
            visible: response.visible && telemetry.hasCurve && telemetry.graphNodes.length > 0
            y: response.height + (visible ? 4 : 0)
            width: parent.width
            height: visible ? implicitHeight : 0
            spacing: 4
            Repeater {
                model: bandKeys.visible ? telemetry.graphNodes : []
                Rectangle {
                    id: key
                    required property var modelData
                    readonly property color tint: response.bandColour(modelData.number)
                    readonly property bool picked: response.selected === modelData.number
                    objectName: "frequencyBandKey_" + modelData.number
                    width: keyText.implicitWidth + 14
                    height: 20
                    radius: Theme.radiusSmall
                    color: picked ? Qt.rgba(tint.r, tint.g, tint.b, 0.30) : "transparent"
                    border { width: picked ? 1.5 : 1; color: tint }
                    opacity: modelData.bypassed ? 0.55 : 1
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.name + (modelData.bypassed ? ", out" : "")
                    Text {
                        id: keyText
                        anchors.centerIn: parent
                        text: modelData.label + "  " + modelData.name
                              + (modelData.place !== undefined && modelData.place !== "" ? ", " + modelData.place : "")
                              + (modelData.bypassed ? " (out)" : "")
                        color: Theme.graphText
                        font { family: Theme.fontFamily; pixelSize: 10; strikeout: false }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: response.selected = key.modelData.number
                        onDoubleClicked: if (key.modelData.hasOn) telemetry.inserts.graphNodeToggle(key.modelData.number)
                    }
                }
            }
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
            id: dynamicsRow
            objectName: "dynamicsGraphs"
            spacing: 8
            // As wide as the panel gives, between its design size and a cap
            // past which it would push the controls off; as tall as it takes
            // for the plot to stay square, a dB across being a dB up.
            readonly property real curveWidth: Math.max(212, Math.min(340, telemetry.width - spacing - 44))
            TransferCurveView {
                objectName: "transferCurve"
                visible: telemetry.graphKind === "transfer"
                width: dynamicsRow.curveWidth
                height: visible ? width - 12 : 0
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
                height: visible ? dynamicsRow.curveWidth - 12 : 0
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
            visible: telemetry.drawn(pts) && (telemetry.graphKind === "none"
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
            label: telemetry.meterLabel(modelData)
            labelWidth: telemetry.meterLabelWidth
            kind: modelData.kind
            readonly property var now: telemetry.inserts.panelMeterValues[modelData.id] !== undefined
                                       ? telemetry.inserts.panelMeterValues[modelData.id] : ({ valid: false })
            valid: now.valid === true && (modelData.kind !== "other" || now.inRange)
            // The LFO's phase is the dot of the shape graph, not a bar; the
            // gain reduction of a transfer curve is its bar.
            visible: telemetry.anyValid && telemetry.groupedIds.indexOf(modelData.id) < 0
                     // The trim panel says in words what these two mean.
                     && modelData.id !== "ref_low" && modelData.id !== "ref_high"
                     && !(telemetry.graphKind === "transfer" && modelData.kind === "gain_reduction")
                     && !(telemetry.graphKind === "shape" && modelData.id === "phase")
                     // How far an EQ's band has moved: on its graph where one is
                     // drawn, else a bar, and only for the bands that do.
                     && !(telemetry.graphKind === "frequency" && telemetry.hasCurve && modelData.id.endsWith("_dyn"))
                     && (now.valid === true || !modelData.id.endsWith("_dyn"))
                     // A band's level is drawn against its threshold, on the band's controls.
                     && !telemetry.graphNodes.some(n => n.levelMeter === modelData.id)
            height: visible ? implicitHeight : 0
            fraction: now.valid === true ? now.fraction : 0
            valueText: now.valid === true ? now.text : ""
        }
    }
    // The one line that stands in for every empty graph and meter. With
    // nothing drawn it has a box of two lines; once graphs are drawn the box
    // is gone (it used to stay, an empty band over the controls), and the
    // "paused" notice lies over the foot of the last graph instead, so the
    // controls do not jump when the data stops or comes back.
    Item {
        id: noData
        objectName: "insertPanelNoDataBox"
        readonly property bool over: telemetry.anyData
        width: parent.width
        height: over || telemetry.nothingToDraw ? 0 : Math.ceil(Theme.textSmall * 2.6)
        Rectangle {
            visible: noData.over && noDataText.visible
            anchors { fill: noDataText; margins: -Theme.space1 }
            radius: Theme.radiusSmall
            color: Theme.panel
            border.color: Theme.caution
        }
        Text {
            id: noDataText
            objectName: "insertPanelNoData"
            visible: (!telemetry.anyData && !telemetry.nothingToDraw) || telemetry.tstate === "stopped"
            y: noData.over ? -height - Theme.space2 - telemetry.spacing : 0
            x: noData.over ? Theme.space1 : 0
            width: parent.width - 2 * x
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
