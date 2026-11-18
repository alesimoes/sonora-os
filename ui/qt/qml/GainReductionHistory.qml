// SPDX-License-Identifier: GPL-3.0-or-later
//
// The last four seconds of gain reduction, oldest first, newest at the right
// edge (docs/design/response-graphs.md section 6). The engine keeps the 120
// points; this draws what it is given and repaints only when a new history
// arrives, never from a timer and never interpolated.
import QtQuick
import Sonora

Item {
    id: view
    property var history: []
    readonly property real range: 24
    readonly property int capacity: 120
    implicitWidth: 240
    implicitHeight: 72
    readonly property real plotH: height - 12

    onHistoryChanged: trace.requestPaint()
    onWidthChanged: { frame.requestPaint(); trace.requestPaint() }
    onHeightChanged: { frame.requestPaint(); trace.requestPaint() }

    Accessible.role: Accessible.Graphic
    Accessible.name: "Gain reduction history"
    Accessible.description: history.length > 0 ? "last " + Math.round(history.length / 30) + " seconds" : "no data"

    Canvas {
        id: frame
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = Theme.graphWell
            ctx.fillRect(0, 0, view.width, view.plotH)
            ctx.lineWidth = 1
            for (const db of [6, 12, 18]) {
                const y = Math.round(view.plotH * db / view.range) + 0.5
                ctx.strokeStyle = Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(view.width, y); ctx.stroke()
            }
            // A line per second: 30 points.
            for (let s = 1; s < 4; ++s) {
                const x = Math.round(view.width * s * 30 / (view.capacity - 1)) + 0.5
                ctx.strokeStyle = Theme.graphGridMinor
                ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, view.plotH); ctx.stroke()
            }
            ctx.strokeStyle = Theme.graphBorder
            ctx.strokeRect(0.5, 0.5, view.width - 1, view.plotH - 1)
            ctx.font = "9px " + Theme.fontFamily + ", sans-serif"
            ctx.fillStyle = Theme.graphAxisText
            ctx.textAlign = "left"; ctx.fillText("-4 s", 0, view.height - 1)
            ctx.textAlign = "right"; ctx.fillText("now", view.width, view.height - 1)
            ctx.fillStyle = Theme.textTertiary
            ctx.textAlign = "center"; ctx.fillText("GR 0..24 dB", view.width / 2, view.height - 1)
        }
    }
    Canvas {
        id: trace
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const h = view.history
            if (!h || h.length < 2) return
            const step = view.width / (view.capacity - 1)
            // Newest at the right edge: a short history starts part way in.
            const x0 = view.width - (h.length - 1) * step
            const yOf = (db) => view.plotH * Math.max(0, Math.min(view.range, db)) / view.range
            ctx.beginPath()
            for (let i = 0; i < h.length; ++i) {
                if (i === 0) ctx.moveTo(x0, yOf(h[i])); else ctx.lineTo(x0 + i * step, yOf(h[i]))
            }
            ctx.lineJoin = "round"; ctx.lineWidth = 1.5; ctx.strokeStyle = Theme.graphThreshold
            ctx.stroke()
            ctx.lineTo(view.width, 0); ctx.lineTo(x0, 0); ctx.closePath()
            ctx.fillStyle = Qt.rgba(Theme.graphThreshold.r, Theme.graphThreshold.g, Theme.graphThreshold.b, 0.35)
            ctx.fill()
        }
    }
    Text {
        visible: !view.history || view.history.length < 2
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: view.plotH / 2 - 7 }
        text: "no history yet"
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
}
