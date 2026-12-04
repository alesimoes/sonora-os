// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Loudness histogram: how long the monitored source spent at each
// short-term loudness, in 0.5 LU bins over the integrated window. The x axis
// is LUFS, the bar height the share of the time in that bin (percent of the
// whole, the tallest bar sets the scale). The target is the white line, its
// tolerance the green band, so the shape reads against what the programme
// should be. No data yet draws the empty well and a dash.
import QtQuick
import Sonora

Item {
    id: view
    property var bins: []             // counts; bin i starts at first + i * step
    property double first: -60
    property double step: 0.5
    property double target: -23
    property double tolerance: 1
    property bool valid: false
    property int tick: 0
    property color ink: "#aeb5ae"
    readonly property double total: {
        let t = 0
        for (let i = 0; i < bins.length; ++i) t += bins[i]
        return t
    }
    readonly property bool hasData: valid && total > 0
    // The widest bin share, in percent: the top of the scale.
    readonly property double peakPercent: {
        let m = 0
        for (let i = 0; i < bins.length; ++i) m = Math.max(m, bins[i])
        return total > 0 ? 100 * m / total : 0
    }
    // The shown bins [first, last]: the ones that hold something with 3 LU
    // round them, never narrower than 20 LU and never past the data.
    readonly property var range: {
        const n = bins.length
        if (n === 0) return [0, 0]
        let lo = n, hi = -1
        for (let i = 0; i < n; ++i) if (bins[i] > 0) { lo = Math.min(lo, i); hi = Math.max(hi, i) }
        const margin = Math.round(3 / step)
        const minSpan = Math.min(n, Math.round(20 / step))
        if (hi < 0) return [0, n - 1]
        lo = Math.max(0, lo - margin); hi = Math.min(n - 1, hi + margin)
        if (hi - lo + 1 < minSpan) {
            lo = Math.max(0, Math.min(n - minSpan, Math.round((hi + lo) / 2 - minSpan / 2)))
            hi = lo + minSpan - 1
        }
        return [lo, hi]
    }
    // The LUFS the well shows from and to; the axis has a mark every 5 LU.
    readonly property double axisLo: first + range[0] * step
    readonly property double axisHi: first + (range[1] + 1) * step
    implicitHeight: 110

    onBinsChanged: canvas.requestPaint()
    onTickChanged: canvas.requestPaint()
    onTargetChanged: canvas.requestPaint()
    onValidChanged: canvas.requestPaint()

    PlateLabel {
        id: title
        x: Theme.space2; y: 0
        text: "Loudness histogram"
        ink: view.ink
    }
    Text {
        anchors { right: parent.right; top: parent.top; rightMargin: Theme.space2 }
        text: view.hasData ? "peak " + view.peakPercent.toFixed(1) + " % of time" : "no data"
        color: "#7d847d"
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    Rectangle {
        id: well
        anchors { left: parent.left; right: parent.right; top: title.bottom; bottom: parent.bottom; topMargin: 2 }
        radius: 3
        color: "#0b0d0e"
        border.color: "#000000"
        Canvas {
            id: canvas
            objectName: "histogramCanvas"
            anchors { fill: parent; margins: 1; bottomMargin: 13 }
            renderTarget: Canvas.Image
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const w = width, h = height
                const n = view.bins.length
                if (n === 0) return
                const lo = view.range[0], hi = view.range[1]
                const span = hi - lo + 1
                const xOf = (lufs) => (lufs - (view.first + lo * view.step)) / (span * view.step) * w
                // The tolerance band and the target.
                ctx.fillStyle = Qt.rgba(Theme.toneWithin.r, Theme.toneWithin.g, Theme.toneWithin.b, 0.18)
                ctx.fillRect(xOf(view.target - view.tolerance), 0, xOf(view.target + view.tolerance) - xOf(view.target - view.tolerance), h)
                let peak = 0
                for (let i = lo; i <= hi; ++i) peak = Math.max(peak, view.bins[i])
                if (view.valid && peak > 0) {
                    const bw = w / span
                    for (let i = lo; i <= hi; ++i) {
                        const c = view.bins[i]
                        if (!(c > 0)) continue
                        const bh = c / peak * (h - 4)
                        const centre = view.first + (i + 0.5) * view.step
                        const d = centre - view.target
                        ctx.fillStyle = d > 3 ? Theme.alarm : d > view.tolerance ? Theme.caution : d < -view.tolerance ? Theme.accent : Theme.toneWithin
                        ctx.fillRect((i - lo) * bw, h - bh, Math.max(1, bw - 0.5), bh)
                    }
                }
                ctx.strokeStyle = "#e8ece6"; ctx.lineWidth = 1.5
                const tx = xOf(view.target)
                ctx.beginPath(); ctx.moveTo(tx, 0); ctx.lineTo(tx, h); ctx.stroke()
            }
        }
        // The axis legends, outside the canvas so they are text.
        Item {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 1; rightMargin: 1 }
            height: 13
            Repeater {
                model: Math.max(0, Math.floor((view.axisHi - view.axisLo) / 5) + 1)
                Text {
                    required property int index
                    readonly property double lufs: Math.ceil(view.axisLo / 5) * 5 + index * 5
                    visible: lufs <= view.axisHi
                    x: (lufs - view.axisLo) / (view.axisHi - view.axisLo) * parent.width - width / 2
                    text: lufs.toFixed(0)
                    color: "#6c726c"
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 } }
                }
            }
            Text {
                anchors { right: parent.right; bottom: parent.bottom }
                text: "LUFS"
                color: "#6c726c"
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
            }
        }
        Text {
            anchors.centerIn: parent
            visible: !view.hasData
            text: "--"
            color: "#4a5a4e"
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle }
        }
    }
}
