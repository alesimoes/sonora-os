// SPDX-License-Identifier: GPL-3.0-or-later
//
// A delay's echoes over time (ADR-0272, slice D): for an impulse, the level of
// the dry signal at 0 and of each repeat at its time, in dB, 0 to 4 s, one bar
// per echo. The left channel has the accent colour, the right another, and a
// plain stereo delay with both times equal draws one set. A bin with no echo
// is the floor and draws nothing. It draws the 128 values it is given.
import QtQuick
import Sonora

Item {
    id: view
    property var curve: []              // 128 dB values over 0..4 s, left
    property var curveRight: []         // right; empty when the plugin has one
    property string emptyText: "waiting for the plugin"
    readonly property real lo: -60
    readonly property real hi: 0
    readonly property real span: 4      // seconds
    readonly property real plotX: 26
    readonly property real plotY: 6
    readonly property real plotW: width - 32
    readonly property real plotH: height - 20
    implicitWidth: 212
    implicitHeight: 200

    function xOf(s) { return plotX + plotW * Math.max(0, Math.min(span, s)) / span }
    function yOf(db) { return plotY + plotH * (1 - (Math.max(lo, Math.min(hi, db)) - lo) / (hi - lo)) }

    onCurveChanged: bars.requestPaint()
    onCurveRightChanged: bars.requestPaint()
    onWidthChanged: { frame.requestPaint(); bars.requestPaint() }
    onHeightChanged: { frame.requestPaint(); bars.requestPaint() }

    Accessible.role: Accessible.Graphic
    Accessible.name: "Echoes over time"
    Accessible.description: curve.length > 1 ? "echo levels over four seconds" : "no data"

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
            for (let db = -60; db <= 0; db += 20) {
                const y = Math.round(view.yOf(db)) + 0.5
                ctx.strokeStyle = Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(view.plotX, y); ctx.lineTo(view.plotX + view.plotW, y); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.textAlign = "right"
                ctx.fillText("" + db, view.plotX - 4, y + 3)
            }
            for (let s = 1; s <= 4; ++s) {
                const x = Math.round(view.xOf(s)) + 0.5
                ctx.strokeStyle = Theme.graphGridMinor
                ctx.beginPath(); ctx.moveTo(x, view.plotY); ctx.lineTo(x, view.plotY + view.plotH); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.textAlign = "center"
                ctx.fillText(s + " s", Math.min(x, view.width - 10), view.plotY + view.plotH + 11)
            }
            ctx.strokeStyle = Theme.graphBorder
            ctx.strokeRect(view.plotX + 0.5, view.plotY + 0.5, view.plotW - 1, view.plotH - 1)
        }
    }

    Canvas {
        id: bars
        anchors.fill: parent
        renderTarget: Canvas.Image
        function draw(ctx, pts, color, offset) {
            const n = pts.length
            const base = view.plotY + view.plotH
            ctx.fillStyle = color
            for (let i = 0; i < n; ++i) {
                if (pts[i] <= view.lo + 0.01) continue
                const x = view.xOf(view.span * i / (n - 1)) + offset
                const y = view.yOf(pts[i])
                ctx.fillRect(x - 1.5, y, 3, base - y)
            }
        }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            if (!view.curve || view.curve.length < 2) return
            draw(ctx, view.curve, Theme.graphCurveSum, -1)
            if (view.curveRight && view.curveRight.length === view.curve.length) draw(ctx, view.curveRight, Theme.graphBand3, 1)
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
