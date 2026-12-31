// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two curves of the Reference view (ADR-0419): the references' average and
// the mix, on one level. A curve that is not there is not drawn.
import QtQuick
import Sonora

Rectangle {
    id: plot
    property var mix: []
    property var reference: []
    color: Theme.graphWell
    border.color: Theme.graphBorder
    radius: Theme.radiusSmall
    clip: true

    onMixChanged: canvas.requestPaint()
    onReferenceChanged: canvas.requestPaint()

    BalanceScale { id: axis }

    // The loudest drawn value, so the curves sit under the top edge.
    function topDb() {
        let top = -1000
        for (const curve of [mix, reference]) {
            for (let i = 0; i < curve.length; ++i) top = Math.max(top, curve[i])
        }
        return top === -1000 ? 10 : Math.ceil((top + 3) / 10) * 10
    }

    Canvas {
        id: canvas
        anchors { fill: parent; margins: 1 }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const top = plot.topDb()
            const span = 50
            const h = height - 16
            const y = (db) => 4 + (top - db) / span * (h - 4)
            const font = Theme.textCaption + "px '" + Theme.fontFamily + "'"
            axis.paintFrequencies(ctx, width, height, Theme.graphGridMinor, Theme.graphAxisText, font)
            ctx.textAlign = "right"
            ctx.textBaseline = "middle"
            for (let db = top; db >= top - span; db -= 10) {
                ctx.strokeStyle = Theme.graphGridMinor
                ctx.beginPath(); ctx.moveTo(axis.left, y(db)); ctx.lineTo(width - axis.right, y(db)); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.fillText(db + " dB", axis.left - 3, y(db))
            }
            const draw = (curve, colour, thick) => {
                if (curve.length !== axis.points) return
                ctx.strokeStyle = colour
                ctx.lineWidth = thick
                ctx.beginPath()
                for (let i = 0; i < curve.length; ++i) {
                    const px = axis.x(i, width), py = y(Math.max(top - span, curve[i]))
                    if (i === 0) ctx.moveTo(px, py)
                    else ctx.lineTo(px, py)
                }
                ctx.stroke()
            }
            draw(plot.reference, Theme.textSecondary, 1.5)
            draw(plot.mix, Theme.accent, 2)
        }
    }
    Row {
        anchors { right: parent.right; top: parent.top; margins: Theme.space1 }
        spacing: Theme.space2
        Text {
            text: "— references"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        Text {
            text: "— your mix"
            color: Theme.accent
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }
}
