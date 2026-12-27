// SPDX-License-Identifier: GPL-3.0-or-later
//
// The gain curves a fade or crossfade will have, drawn from the engine's own
// law (SessionModel.fadeGain), so what the dialog shows is what is heard. A
// crossfade shows both clips' curves with the cut as a dashed line, where
// the alignment puts it: at the right end for Pre, the left for Post.
import QtQuick
import Sonora

Item {
    id: preview
    property var session: null
    property string kind: "crossfade"      // fade_in, fade_out, fade_both or crossfade
    property string shape: "equal_power"
    property string align: "centre"
    implicitHeight: 96

    onKindChanged: canvas.requestPaint()
    onShapeChanged: canvas.requestPaint()
    onAlignChanged: canvas.requestPaint()
    onSessionChanged: canvas.requestPaint()

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusSmall
        color: Theme.meterWell
        border.color: Theme.borderSubtle
    }
    Canvas {
        id: canvas
        objectName: "fadePreviewCanvas"
        anchors { fill: parent; margins: 1 }
        renderTarget: Canvas.Image
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            if (!preview.session) return
            const w = width, h = height, pad = 8
            const steps = 48
            const yOf = g => h - pad - g * (h - 2 * pad)
            const trace = (rising, colour, from = 0, to = 1) => {
                ctx.beginPath()
                for (let i = 0; i <= steps; ++i) {
                    const x = i / steps
                    const g = preview.session.fadeGain(preview.shape, rising ? x : 1 - x)
                    const px = pad + (from + x * (to - from)) * (w - 2 * pad)
                    if (i === 0) ctx.moveTo(px, yOf(g))
                    else ctx.lineTo(px, yOf(g))
                }
                ctx.strokeStyle = colour
                ctx.lineWidth = 2
                ctx.stroke()
            }
            if (preview.kind === "crossfade") {
                const cutX = preview.align === "pre" ? w - pad
                           : preview.align === "post" ? pad : w / 2
                ctx.setLineDash([4, 3])
                ctx.beginPath()
                ctx.moveTo(cutX, pad / 2)
                ctx.lineTo(cutX, h - pad / 2)
                ctx.strokeStyle = Theme.textTertiary
                ctx.lineWidth = 1
                ctx.stroke()
                ctx.setLineDash([])
                trace(false, Theme.textSecondary)
                trace(true, Theme.accent)
            } else if (preview.kind === "fade_both") {
                // Each picked clip: in at its start, out at its end.
                trace(true, Theme.accent, 0, 0.4)
                trace(false, Theme.accent, 0.6, 1)
            } else {
                trace(preview.kind === "fade_in", Theme.accent)
            }
        }
    }
}
