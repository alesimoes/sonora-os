// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix minus references (ADR-0419): excess red, missing blue, strong from
// 1.5 dB, each region labelled with its frequency, its figure and, when the
// engine measures sources, who occupies it.
import QtQuick
import Sonora

Rectangle {
    id: plot
    property var difference: []
    // [{first, last, peak, peakHz, peakDb, label, owner, colour}]
    property var regions: []
    color: Theme.graphWell
    border.color: Theme.graphBorder
    radius: Theme.radiusSmall
    clip: true

    readonly property real strongDb: 1.5
    readonly property real rangeDb: {
        let most = 8
        for (let i = 0; i < difference.length; ++i) most = Math.max(most, Math.abs(difference[i]))
        return Math.min(24, Math.ceil(most / 2) * 2)
    }
    readonly property real plotH: height - 18
    readonly property real zeroY: 2 + plotH / 2
    function yOf(db) { return zeroY - Math.max(-rangeDb, Math.min(rangeDb, db)) / rangeDb * (plotH / 2) }

    readonly property real labelW: 112
    readonly property real labelH: 28
    // Above an excess and under a gap; a label that would cover another goes
    // one row further out, then back towards the other edge.
    readonly property var labels: {
        const placed = []
        for (let i = 0; i < regions.length; ++i) {
            const r = regions[i]
            const left = Math.max(0, Math.min(width - labelW, axis.x(r.peak, width) - labelW / 2))
            const up = r.peakDb > 0
            const near = up ? yOf(r.peakDb) - labelH - 2 : yOf(r.peakDb) + 2
            let top = 0
            for (let row = 0; row < 8; ++row) {
                const away = row < 4 ? row : -(row - 3)
                top = Math.max(0, Math.min(plotH - labelH, near + (up ? -away : away) * labelH))
                if (!placed.some(p => Math.abs(p.x - left) < labelW && Math.abs(p.y - top) < labelH)) break
            }
            placed.push({ x: left, y: top, text: r.label, owner: r.owner, colour: r.colour })
        }
        return placed
    }

    onDifferenceChanged: canvas.requestPaint()

    BalanceScale { id: axis }

    Canvas {
        id: canvas
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const font = Theme.textCaption + "px '" + Theme.fontFamily + "'"
            axis.paintFrequencies(ctx, width, height, Theme.graphGridMinor, Theme.graphAxisText, font)
            ctx.textAlign = "right"
            ctx.textBaseline = "middle"
            const every = plot.rangeDb > 12 ? 4 : 2
            for (let db = -plot.rangeDb; db <= plot.rangeDb; db += every) {
                ctx.strokeStyle = db === 0 ? Theme.graphZero : Theme.graphGridMinor
                ctx.beginPath(); ctx.moveTo(axis.left, plot.yOf(db)); ctx.lineTo(width - axis.right, plot.yOf(db)); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.fillText((db > 0 ? "+" : "") + db, axis.left - 3, plot.yOf(db))
            }
            const step = axis.step(width)
            for (let i = 0; i < plot.difference.length; ++i) {
                const d = plot.difference[i]
                ctx.fillStyle = d > 0 ? Theme.alarm : Theme.kindAudio
                ctx.globalAlpha = Math.abs(d) >= plot.strongDb ? 0.9 : 0.35
                const top = Math.min(plot.yOf(d), plot.zeroY)
                ctx.fillRect(axis.x(i, width) - step / 2, top, step + 0.5, Math.abs(plot.yOf(d) - plot.zeroY))
            }
            ctx.globalAlpha = 1
        }
    }
    Repeater {
        model: plot.labels
        delegate: Column {
            required property var modelData
            objectName: "balanceRegionLabel"
            x: modelData.x
            y: modelData.y
            width: plot.labelW
            readonly property string text: modelData.text
            readonly property string owner: modelData.owner
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: parent.text
                color: Theme.graphText
                style: Text.Outline
                styleColor: Theme.graphWell
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                visible: parent.owner.length > 0
                text: parent.owner
                elide: Text.ElideRight
                color: modelData.colour >= 0 ? Theme.paletteColour(modelData.colour) : Theme.graphText
                style: Text.Outline
                styleColor: Theme.graphWell
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
            }
        }
    }
}
