// SPDX-License-Identifier: GPL-3.0-or-later
//
// The spectrum of a plugin's audio (ADR-0272, docs/design/response-graphs.md
// section 7). It draws the bins it is given and runs no FFT: the engine
// folded them into 96 log-spaced bins and smoothed them already.
//
// Standalone it shows `post` as a filled polygon with a peak-hold line over
// -96..0 dBFS. `embedded` is the overlay inside FrequencyResponseView: `pre`
// as a dim fill and `post` as a 1 px outline over -84..-12 dBFS across the
// whole plot, with no grid or labels.
//
// No data is said, not drawn as silence: before the first frame the plot
// is empty with a chip, and a frame older than half a second tints the last
// one and says so.
import QtQuick
import Sonora

Item {
    id: root
    property var pre: []
    property var post: []
    property bool embedded: false
    // The overlay's plot rectangle is the item itself; standalone leaves
    // room for the gutters.
    readonly property real gutterLeft: embedded ? 0 : 40
    readonly property real gutterBottom: embedded ? 0 : 18
    readonly property real gutterRight: embedded ? 0 : 4
    readonly property real gutterTop: embedded ? 0 : 6
    readonly property real dbTop: embedded ? -12 : 0
    readonly property real dbBottom: embedded ? -84 : -96
    // No frame for this long: stale.
    property int staleMs: 500
    readonly property bool hasData: post.length > 0 || pre.length > 0
    property bool stale: false
    property real lastFrame: 0
    // Per-bin peak: held 1.5 s, then falls 12 dB/s (the engine sends only
    // the current bins, so the view keeps it).
    property var peaks: []
    property var peakAt: []
    implicitWidth: 560
    implicitHeight: 120

    function a(c, alpha) { return Qt.rgba(c.r, c.g, c.b, alpha) }

    onPostChanged: {
        lastFrame = Date.now()
        stale = false
        updatePeaks()
        plot.requestPaint()
    }
    onPreChanged: plot.requestPaint()
    onStaleChanged: plot.requestPaint()
    onWidthChanged: { grid.requestPaint(); plot.requestPaint() }
    onHeightChanged: { grid.requestPaint(); plot.requestPaint() }

    function updatePeaks() {
        const now = Date.now()
        const p = root.peaks.length === post.length ? root.peaks.slice() : []
        const t = root.peakAt.length === post.length ? root.peakAt.slice() : []
        for (let i = 0; i < post.length; ++i) {
            const v = post[i]
            let held = p.length > i ? p[i] : -Infinity
            if (p.length > i) held -= 12 * Math.max(0, (now - t[i] - 1500) / 1000)
            if (p.length <= i || v >= held) { p[i] = v; t[i] = now }
            else { p[i] = held; t[i] = now - 1500 }
        }
        root.peaks = p
        root.peakAt = t
    }

    // The staleness check is its own timer: no frame arriving is the case
    // that cannot call in. It repaints only when the state flips.
    Timer {
        interval: 250
        repeat: true
        running: root.visible && root.lastFrame > 0
        onTriggered: root.stale = Date.now() - root.lastFrame > root.staleMs
    }

    // Static frame: never repainted by data.
    Canvas {
        id: grid
        anchors.fill: parent
        visible: !root.embedded
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const pw = width - root.gutterLeft - root.gutterRight
            const ph = height - root.gutterTop - root.gutterBottom
            ctx.fillStyle = Theme.graphWell
            ctx.fillRect(root.gutterLeft, root.gutterTop, pw, ph)
            ctx.font = "9px " + Theme.fontFamily + ", sans-serif"
            ctx.lineWidth = 1
            ctx.textAlign = "right"
            for (const db of [-24, -48, -72]) {
                const y = Math.round(root.gutterTop + ph * (db - root.dbTop) / (root.dbBottom - root.dbTop)) + 0.5
                ctx.strokeStyle = Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(root.gutterLeft, y); ctx.lineTo(root.gutterLeft + pw, y); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.fillText("" + db, root.gutterLeft - 4, y + 3)
            }
            ctx.textAlign = "center"
            for (const f of [20, 100, 1000, 10000, 20000]) {
                const x = Math.round(root.gutterLeft + pw * Math.log(f / 20) / Math.log(1000)) + 0.5
                ctx.strokeStyle = Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(x, root.gutterTop); ctx.lineTo(x, root.gutterTop + ph); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.fillText(f >= 1000 ? (f / 1000) + "k" : "" + f, Math.min(x, width - 10), height - 4)
            }
            ctx.strokeStyle = Theme.graphBorder
            ctx.strokeRect(root.gutterLeft + 0.5, root.gutterTop + 0.5, pw - 1, ph - 1)
        }
    }

    Canvas {
        id: plot
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const x0 = root.gutterLeft, y0 = root.gutterTop
            const pw = width - x0 - root.gutterRight
            const ph = height - y0 - root.gutterBottom
            const span = root.dbTop - root.dbBottom
            function px(i, n) { return x0 + pw * (i + 0.5) / n }
            function py(db) { return y0 + ph * (1 - (Math.max(root.dbBottom, Math.min(root.dbTop, db)) - root.dbBottom) / span) }
            function trace(bins) {
                ctx.beginPath()
                for (let i = 0; i < bins.length; ++i) {
                    if (i === 0) ctx.moveTo(px(i, bins.length), py(bins[i]))
                    else ctx.lineTo(px(i, bins.length), py(bins[i]))
                }
            }
            function polygon(bins) {
                trace(bins)
                ctx.lineTo(px(bins.length - 1, bins.length), y0 + ph)
                ctx.lineTo(px(0, bins.length), y0 + ph)
                ctx.closePath()
            }
            const tint = root.stale ? Theme.graphStale : Theme.graphCurveSum
            if (root.embedded) {
                if (root.pre.length > 1) { ctx.fillStyle = root.stale ? root.a(Theme.graphStale, 0.12) : Theme.graphPreFill; polygon(root.pre); ctx.fill() }
                if (root.post.length > 1) {
                    ctx.lineWidth = 1
                    ctx.strokeStyle = root.stale ? root.a(Theme.graphStale, 0.5) : Theme.graphPostLine
                    trace(root.post); ctx.stroke()
                }
                return
            }
            if (root.post.length > 1) {
                ctx.fillStyle = root.a(tint, root.stale ? 0.12 : 0.28)
                polygon(root.post); ctx.fill()
                ctx.lineWidth = 1.5
                ctx.strokeStyle = root.a(tint, root.stale ? 0.5 : 1)
                trace(root.post); ctx.stroke()
            }
            if (root.peaks.length > 1) {
                ctx.lineWidth = 1
                ctx.setLineDash([2, 2])
                ctx.strokeStyle = Theme.graphPeak
                trace(root.peaks); ctx.stroke()
                ctx.setLineDash([])
            }
        }
    }

    Rectangle {
        visible: !root.hasData || root.stale
        anchors.centerIn: parent
        width: chip.implicitWidth + 16
        height: 20
        radius: Theme.radiusSmall
        color: Theme.window
        border.color: Theme.graphBorder
        Text {
            id: chip
            anchors.centerIn: parent
            text: "no signal data"
            color: Theme.graphText
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Accessible.role: Accessible.Graphic
    Accessible.name: "Spectrum"
    Accessible.description: root.hasData ? (root.stale ? "no signal data" : "live spectrum") : "no signal data"
}
