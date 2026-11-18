// SPDX-License-Identifier: GPL-3.0-or-later
//
// The harmonics a saturating plugin adds, as a bar chart: harmonics 2 to 8 of
// a -12 dBFS sine, in dB below the fundamental, from the plugin's analytic
// model (ADR-0272, slice D). Even harmonics and odd ones have a colour each,
// and the number under each bar is never left to colour alone. It draws the
// seven values it is given and repaints only when they change.
import QtQuick
import Sonora

Item {
    id: view
    property var levels: []             // 7 dB values, harmonics 2..8
    property string emptyText: "waiting for the plugin"
    readonly property real lo: -90
    readonly property real hi: 0
    readonly property real plotX: 26
    readonly property real plotY: 6
    readonly property real plotW: width - 32
    readonly property real plotH: height - 20
    implicitWidth: 212
    implicitHeight: 200

    function yOf(db) { return plotY + plotH * (1 - (Math.max(lo, Math.min(hi, db)) - lo) / (hi - lo)) }

    onLevelsChanged: bars.requestPaint()
    onWidthChanged: { frame.requestPaint(); bars.requestPaint() }
    onHeightChanged: { frame.requestPaint(); bars.requestPaint() }

    Accessible.role: Accessible.Graphic
    Accessible.name: "Harmonics 2 to 8"
    Accessible.description: levels.length > 0 ? "second harmonic " + Math.round(levels[0]) + " dB, third " + Math.round(levels[1]) + " dB" : "no data"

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
            for (let db = -80; db <= 0; db += 20) {
                const y = Math.round(view.yOf(db)) + 0.5
                ctx.strokeStyle = Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(view.plotX, y); ctx.lineTo(view.plotX + view.plotW, y); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.textAlign = "right"
                ctx.fillText("" + db, view.plotX - 4, y + 3)
            }
            ctx.strokeStyle = Theme.graphBorder
            ctx.strokeRect(view.plotX + 0.5, view.plotY + 0.5, view.plotW - 1, view.plotH - 1)
            ctx.fillStyle = Theme.graphAxisText
            ctx.textAlign = "center"
            const slot = view.plotW / 7
            for (let k = 0; k < 7; ++k) ctx.fillText("" + (k + 2), view.plotX + slot * (k + 0.5), view.plotY + view.plotH + 11)
        }
    }

    Canvas {
        id: bars
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const v = view.levels
            if (!v || v.length < 7) return
            const slot = view.plotW / 7
            const w = Math.max(4, slot * 0.6)
            const base = view.plotY + view.plotH
            for (let k = 0; k < 7; ++k) {
                const y = view.yOf(v[k])
                if (base - y < 1) continue
                // Harmonic 2 is even: the even ones warm, the odd ones cool.
                ctx.fillStyle = ((k + 2) % 2 === 0) ? Theme.graphBand3 : Theme.graphBand0
                ctx.fillRect(view.plotX + slot * (k + 0.5) - w / 2, y, w, base - y)
            }
        }
    }

    Rectangle {
        visible: !view.levels || view.levels.length < 7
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
