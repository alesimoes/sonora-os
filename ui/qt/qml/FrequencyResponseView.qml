// SPDX-License-Identifier: GPL-3.0-or-later
//
// An EQ's frequency response (docs/design/response-graphs.md section 3):
// the sum of its bands on a log 20 Hz..20 kHz axis, one draggable node per
// band, and the spectrum before and after the plugin behind the curve.
//
// The view changes nothing. A drag, the wheel, a double-click and the
// keyboard come out as signals the panel turns into ordinary parameter
// edits (undoable, automation-aware). While a node is held it is drawn at
// the pointer; the curve is the plugin's own, from the telemetry, so a
// curve that lags the pointer by a frame is honest and a node that lags it
// would not be.
//
// No curve, no line: before the first frame the well says so instead of
// drawing a flat 0 dB that would read as a response.
import QtQuick
import Sonora

Item {
    id: view
    property var curve: []              // 128 dB values on the log grid
    property var selectedCurve: []      // optional: the selected band alone
    property var nodes: []              // InsertModel::panelNodes
    property var spectrumPre: []
    property var spectrumPost: []
    property var meterValues: ({})      // InsertModel::panelMeterValues
    property real dbRange: 18
    property int selected: 0            // band number, 0 none
    property bool readOnly: false
    property string emptyText: "waiting for the plugin"
    signal nodeMoved(int number, real hz, real db)
    signal nodeReleased()
    signal nodeWheel(int number, int steps)
    signal nodeToggled(int number)
    signal nodeReset(int number)

    // Gutters in px at any size: left 40, right 4, top 6, bottom 18.
    readonly property real plotX: 40
    readonly property real plotY: 6
    readonly property real plotW: width - 44
    readonly property real plotH: height - 24
    readonly property var xLabels: [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]
    // The node being held: the number and where the pointer put it.
    property int heldBand: 0
    property int hoverBand: 0
    property real heldHz: 0
    property real heldDb: 0
    property var press: ({ x: 0, y: 0, hz: 0, db: 0 })
    implicitWidth: 560
    implicitHeight: 240
    visible: width >= 360 && height >= 160 ? true : false

    function xOf(hz) { return plotX + plotW * Math.log(hz / 20) / Math.log(1000) }
    function yOf(db) { return plotY + plotH / 2 - Math.max(-dbRange, Math.min(dbRange, db)) / dbRange * plotH / 2 }
    function hzAt(x) { return 20 * Math.pow(1000, Math.max(0, Math.min(1, (x - plotX) / plotW))) }
    function dbAt(y) { return Math.max(-dbRange, Math.min(dbRange, (plotY + plotH / 2 - y) / (plotH / 2) * dbRange)) }
    function fmtHz(f) { return f >= 1000 ? (f / 1000).toFixed(2) + " kHz" : Math.round(f) + " Hz" }
    function fmtDb(d) { return (d >= 0 ? "+" : "") + d.toFixed(1) + " dB" }
    function bandColour(n) { return Theme["graphBand" + ((n - 1) % 8)] }
    function a(c, alpha) { return Qt.rgba(c.r, c.g, c.b, alpha) }
    function nodeOf(n) { for (const b of (nodes || [])) if (b.number === n) return b; return null }
    function shownHz(b) { return view.heldBand === b.number ? view.heldHz : b.freq }
    function shownDb(b) { return !b.hasGain ? 0 : (view.heldBand === b.number ? view.heldDb : b.gain) }

    onCurveChanged: lines.requestPaint()
    onSelectedCurveChanged: lines.requestPaint()
    onNodesChanged: lines.requestPaint()
    onSelectedChanged: lines.requestPaint()
    onDbRangeChanged: { frame.requestPaint(); lines.requestPaint() }
    onWidthChanged: { frame.requestPaint(); lines.requestPaint() }
    onHeightChanged: { frame.requestPaint(); lines.requestPaint() }

    Accessible.role: Accessible.Graphic
    Accessible.name: "Frequency response"

    // The never-repainted frame: grid, labels, well.
    Canvas {
        id: frame
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = Theme.graphWell
            ctx.fillRect(view.plotX, view.plotY, view.plotW, view.plotH)
            ctx.lineWidth = 1
            for (let d = 10; d <= 10000; d *= 10) {
                for (let m = 2; m <= 9; ++m) {
                    const f = d * m
                    if (f > 20000 || m === 10) break
                    if (f === 100 || f === 1000 || f === 10000) continue
                    const x = Math.round(view.xOf(f)) + 0.5
                    ctx.strokeStyle = Theme.graphGridMinor
                    ctx.beginPath(); ctx.moveTo(x, view.plotY); ctx.lineTo(x, view.plotY + view.plotH); ctx.stroke()
                }
            }
            for (const f of [100, 1000, 10000]) {
                const x = Math.round(view.xOf(f)) + 0.5
                ctx.strokeStyle = Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(x, view.plotY); ctx.lineTo(x, view.plotY + view.plotH); ctx.stroke()
            }
            ctx.font = "10px " + Theme.fontFamily + ", sans-serif"
            ctx.textAlign = "right"
            for (let db = -view.dbRange; db <= view.dbRange + 0.01; db += 6) {
                const y = Math.round(view.yOf(db)) + 0.5
                ctx.strokeStyle = db === 0 ? Theme.graphZero : Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(view.plotX, y); ctx.lineTo(view.plotX + view.plotW, y); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.fillText((db > 0 ? "+" : "") + Math.round(db), view.plotX - 6, y + 3)
            }
            ctx.font = "9px " + Theme.fontFamily + ", sans-serif"
            ctx.textAlign = "left"
            // Spec: top-left of the gutter, where "+18" already stands; the
            // unit goes bottom-left, clear of every tick label.
            ctx.fillText("dB", 6, view.height - 4)
            ctx.font = "10px " + Theme.fontFamily + ", sans-serif"
            ctx.textAlign = "center"
            for (const f of view.xLabels) {
                const label = f >= 1000 ? (f / 1000) + "k" : "" + f
                ctx.fillText(label, Math.min(view.xOf(f), view.width - ctx.measureText(label).width / 2 - 2), view.height - 4)
            }
            ctx.strokeStyle = Theme.graphBorder
            ctx.strokeRect(view.plotX + 0.5, view.plotY + 0.5, view.plotW - 1, view.plotH - 1)
        }
    }

    // Pre and post, behind the curves (draw order: grid, pre, post, ...).
    SpectrumAnalyzer {
        x: view.plotX; y: view.plotY; width: view.plotW; height: view.plotH
        embedded: true
        pre: view.spectrumPre
        post: view.spectrumPost
    }

    Canvas {
        id: lines
        x: view.plotX; y: view.plotY; width: view.plotW; height: view.plotH
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const pts = view.curve
            if (!pts || pts.length < 2) return
            const zero = view.plotH / 2
            function ay(db) { return zero - Math.max(-view.dbRange, Math.min(view.dbRange, db)) / view.dbRange * zero }
            function line(vals) {
                ctx.beginPath()
                for (let i = 0; i < vals.length; ++i) {
                    const x = view.plotW * i / (vals.length - 1)
                    if (i === 0) ctx.moveTo(x, ay(vals[i])); else ctx.lineTo(x, ay(vals[i]))
                }
            }
            function fillToZero(vals, colour) {
                line(vals)
                ctx.lineTo(view.plotW, zero); ctx.lineTo(0, zero); ctx.closePath()
                ctx.fillStyle = colour; ctx.fill()
            }
            const sel = view.nodeOf(view.selected)
            if (view.selectedCurve.length > 1 && sel !== null) {
                const c = view.bandColour(sel.number)
                fillToZero(view.selectedCurve, view.a(c, 0.12))
                ctx.lineWidth = 1.5; ctx.strokeStyle = c
                ctx.setLineDash(sel.bypassed ? [3, 3] : [])
                line(view.selectedCurve); ctx.stroke(); ctx.setLineDash([])
            }
            fillToZero(pts, view.a(Theme.graphCurveSum, 0.10))
            ctx.lineWidth = 2; ctx.lineJoin = "round"; ctx.strokeStyle = Theme.graphCurveSum
            line(pts); ctx.stroke()
        }
    }

    // Under the nodes: how far each dynamic band stands from its set gain now.
    Repeater {
        model: view.nodes
        GraphDynamic {
            required property var modelData
            objectName: "graphDyn_" + modelData.number
            reading: view.meterValues[modelData.dynMeter]
            visible: view.curve.length > 1 && !modelData.bypassed && reading !== undefined && reading.valid === true
            readonly property var level: view.meterValues[modelData.levelMeter]
            over: level !== undefined && level.valid === true && modelData.hasThreshold === true
                  && level.value > modelData.threshold
            tint: view.bandColour(modelData.number)
            nodeX: view.xOf(view.shownHz(modelData))
            setY: view.yOf(view.shownDb(modelData))
            nowY: view.yOf(view.shownDb(modelData)
                          + (reading !== undefined && reading.valid === true ? reading.value : 0))
            rightEdge: view.plotX + view.plotW
        }
    }

    Repeater {
        model: view.nodes
        GraphNode {
            id: gn
            required property var modelData
            band: modelData
            bandColour: view.bandColour(modelData.number)
            selected: view.selected === modelData.number
            readOnly: view.readOnly
            visible: view.curve.length > 1
            // The held node, then the selected one, lie over the rest: two bands at the
            // same frequency and gain stack, and the one under was out of reach.
            z: view.heldBand === modelData.number ? 2 : view.selected === modelData.number ? 1 : 0
            x: view.xOf(view.shownHz(modelData)) - width / 2
            y: view.yOf(view.shownDb(modelData)) - height / 2
            onPicked: view.selected = modelData.number
            onHoveredChanged: view.hoverBand = hovered ? modelData.number : (view.hoverBand === modelData.number ? 0 : view.hoverBand)
            onPressedAt: (px, py) => {
                view.press = { x: px, y: py, hz: modelData.freq, db: modelData.hasGain ? modelData.gain : 0 }
                view.heldBand = modelData.number; view.heldHz = modelData.freq; view.heldDb = view.press.db
            }
            onDraggedTo: (px, py, fine) => {
                // Fine: a tenth of the pointer's travel from where it was held.
                const hz = fine ? view.press.hz * Math.pow(1000, (px - view.press.x) * 0.1 / view.plotW)
                                : view.hzAt(px)
                const db = fine ? view.press.db - (py - view.press.y) * 0.1 / (view.plotH / 2) * view.dbRange
                                : view.dbAt(py)
                view.heldHz = Math.max(modelData.fMin, Math.min(modelData.fMax, hz))
                view.heldDb = modelData.hasGain ? Math.max(modelData.gMin, Math.min(modelData.gMax, db)) : 0
                view.nodeMoved(modelData.number, view.heldHz, view.heldDb)
            }
            onReleased: { view.heldBand = 0; view.nodeReleased() }
            onWheeled: (s) => view.nodeWheel(modelData.number, s)
            onToggled: view.nodeToggled(modelData.number)
            onReset: view.nodeReset(modelData.number)
            onStepped: (dx, dy, fine, q) => {
                if (q) { view.nodeWheel(modelData.number, dx + dy); return }
                const hz = modelData.freq * Math.pow(2, dx * (fine ? 1 / 48 : 1 / 12))
                const db = modelData.gain + dy * (fine ? 0.1 : 0.5)
                view.nodeMoved(modelData.number, Math.max(modelData.fMin, Math.min(modelData.fMax, hz)),
                               Math.max(modelData.gMin, Math.min(modelData.gMax, db)))
                view.nodeReleased()
            }
        }
    }

    // While a node is held or pointed at: where it is, and Q too when it
    // can be wheeled. Flipped when it would leave the plot.
    Rectangle {
        readonly property var b: view.nodeOf(view.heldBand !== 0 ? view.heldBand : view.hoverBand)
        visible: b !== null
        readonly property real nx: b !== null ? view.xOf(view.shownHz(b)) : 0
        readonly property real ny: b !== null ? view.yOf(view.shownDb(b)) : 0
        x: nx + 16 + width > view.plotX + view.plotW ? nx - 16 - width : nx + 16
        y: ny - 34 < view.plotY ? ny + 16 : ny - 34
        width: Math.max(104, readout.implicitWidth + 16); height: 18
        radius: 3
        color: Theme.window
        border.color: Theme.graphBorder
        Text {
            id: readout
            anchors.centerIn: parent
            text: parent.b === null ? "" : view.fmtHz(view.shownHz(parent.b))
                  + (parent.b.hasGain ? "  " + view.fmtDb(view.shownDb(parent.b)) : "")
                  + (parent.b.hasQ ? "  Q " + parent.b.q.toFixed(1) : "")
                  + (parent.b.place !== undefined && parent.b.place !== "" ? "  " + parent.b.place : "")
            color: Theme.graphText
            font { family: Theme.fontFamily; pixelSize: 10 }
        }
    }

    Rectangle {
        visible: !view.curve || view.curve.length < 2
        anchors.centerIn: parent
        width: msg.implicitWidth + 16; height: 20; radius: Theme.radiusSmall
        color: Theme.window
        border.color: Theme.graphBorder
        Text {
            id: msg
            anchors.centerIn: parent
            text: view.emptyText
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
