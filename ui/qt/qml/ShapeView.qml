// SPDX-License-Identifier: GPL-3.0-or-later
//
// A modulation plugin's LFO: one period of its shape, -1 to +1 times the
// depth, with a dot at the live phase (ADR-0272, slice D). The right channel's
// curve is drawn too when the stereo spread moves it off the left's. The dot
// is placed from the phase the plugin publishes, without animation, so it
// does not lag the sound; with no phase it is not drawn (a dot parked at
// zero would read as a stopped LFO).
import QtQuick
import Sonora

Item {
    id: view
    property var curve: []              // 128 points over one period, -1..1 times depth
    property var curveRight: []         // the right channel's, when it differs
    property bool hasPhase: false
    property real phase: 0              // cycles, 0..1
    property bool live: true
    property string emptyText: "waiting for the plugin"
    readonly property real plotX: 26
    readonly property real plotY: 6
    readonly property real plotW: width - 32
    readonly property real plotH: height - 20
    readonly property bool differs: {
        const l = curve, r = curveRight
        if (!l || !r || l.length < 2 || r.length !== l.length) return false
        for (let i = 0; i < l.length; ++i) if (Math.abs(l[i] - r[i]) > 0.005) return true
        return false
    }
    implicitWidth: 212
    implicitHeight: 200

    function xOf(t) { return plotX + plotW * Math.max(0, Math.min(1, t)) }
    function yOf(v) { return plotY + plotH * (1 - (Math.max(-1, Math.min(1, v)) + 1) / 2) }
    // The curve's value at a phase, between its two nearest points.
    function valueAt(pts, t) {
        if (!pts || pts.length < 2) return 0
        const x = Math.max(0, Math.min(1, t)) * (pts.length - 1)
        const i = Math.min(pts.length - 2, Math.floor(x))
        return pts[i] + (pts[i + 1] - pts[i]) * (x - i)
    }

    onCurveChanged: lines.requestPaint()
    onCurveRightChanged: lines.requestPaint()
    onLiveChanged: lines.requestPaint()
    onWidthChanged: { frame.requestPaint(); lines.requestPaint() }
    onHeightChanged: { frame.requestPaint(); lines.requestPaint() }

    Accessible.role: Accessible.Graphic
    Accessible.name: "LFO shape"
    Accessible.description: curve.length > 1 ? (hasPhase ? "phase " + Math.round(phase * 100) + " percent" : "one period") : "no data"

    Canvas {
        id: frame
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = Theme.graphWell
            ctx.fillRect(view.plotX, view.plotY, view.plotW, view.plotH)
            ctx.font = "9px " + Theme.fontFamily + ", sans-serif"
            ctx.lineWidth = 1
            for (const v of [-1, -0.5, 0, 0.5, 1]) {
                const y = Math.round(view.yOf(v)) + 0.5
                ctx.strokeStyle = v === 0 ? Theme.graphZero : Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(view.plotX, y); ctx.lineTo(view.plotX + view.plotW, y); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.textAlign = "right"
                ctx.fillText(v > 0 ? "+" + v : "" + v, view.plotX - 4, y + 3)
            }
            for (const t of [0.25, 0.5, 0.75]) {
                const x = Math.round(view.xOf(t)) + 0.5
                ctx.strokeStyle = Theme.graphGridMinor
                ctx.beginPath(); ctx.moveTo(x, view.plotY); ctx.lineTo(x, view.plotY + view.plotH); ctx.stroke()
            }
            ctx.strokeStyle = Theme.graphBorder
            ctx.strokeRect(view.plotX + 0.5, view.plotY + 0.5, view.plotW - 1, view.plotH - 1)
            ctx.fillStyle = Theme.graphAxisText
            ctx.textAlign = "left"; ctx.fillText("0", view.plotX, view.plotY + view.plotH + 11)
            ctx.textAlign = "right"; ctx.fillText("1 cycle", view.plotX + view.plotW, view.plotY + view.plotH + 11)
        }
    }

    Canvas {
        id: lines
        anchors.fill: parent
        renderTarget: Canvas.Image
        function trace(ctx, pts) {
            ctx.beginPath()
            for (let i = 0; i < pts.length; ++i) {
                const x = view.xOf(i / (pts.length - 1)), y = view.yOf(pts[i])
                if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y)
            }
            ctx.stroke()
        }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            if (!view.curve || view.curve.length < 2) return
            ctx.lineJoin = "round"
            if (view.differs) {
                ctx.lineWidth = 1.5
                ctx.strokeStyle = Theme.graphBand3
                trace(ctx, view.curveRight)
            }
            ctx.lineWidth = 2
            ctx.strokeStyle = view.live ? Theme.graphCurveSum : Qt.rgba(Theme.graphStale.r, Theme.graphStale.g, Theme.graphStale.b, 0.8)
            trace(ctx, view.curve)
        }
    }

    Canvas {
        id: dot
        anchors.fill: parent
        visible: view.hasPhase && view.curve.length > 1
        renderTarget: Canvas.Image
        property real dx: view.xOf(view.phase)
        property real dy: view.yOf(view.valueAt(view.curve, view.phase))
        onDxChanged: requestPaint()
        onDyChanged: requestPaint()
        onVisibleChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.lineWidth = 1; ctx.setLineDash([2, 2]); ctx.strokeStyle = Qt.rgba(Theme.graphLevel.r, Theme.graphLevel.g, Theme.graphLevel.b, 0.8)
            ctx.beginPath(); ctx.moveTo(dx, dy); ctx.lineTo(dx, view.plotY + view.plotH); ctx.stroke()
            ctx.setLineDash([])
            ctx.beginPath(); ctx.arc(dx, dy, 5, 0, 2 * Math.PI)
            ctx.fillStyle = Theme.graphLevel; ctx.fill()
            ctx.lineWidth = 1.5; ctx.strokeStyle = Theme.graphText; ctx.stroke()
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
