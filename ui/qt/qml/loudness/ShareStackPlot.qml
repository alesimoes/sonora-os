// SPDX-License-Identifier: GPL-3.0-or-later
//
// Who occupies each frequency (ADR-0419): the sources' parts of the sum, one
// on another, before the Master's chain. The five largest in their track or
// bus colour, the rest "Other".
import QtQuick
import Sonora

Item {
    id: plot
    // [{name, colour, share: [109]}]
    property var shares: []

    function colourOf(slice) { return slice.colour >= 0 ? Theme.paletteColour(slice.colour) : Theme.textTertiary }
    onSharesChanged: canvas.requestPaint()

    BalanceScale { id: axis }

    Text {
        id: title
        text: "Who occupies each frequency (% before the master)"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: title.bottom; bottom: legend.top; topMargin: 2
                  bottomMargin: 2 }
        color: Theme.graphWell
        border.color: Theme.graphBorder
        radius: Theme.radiusSmall
        clip: true
        Canvas {
            id: canvas
            anchors.fill: parent
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const h = height - 18
                const y = (part) => 2 + (1 - part) * h
                const base = new Array(axis.points).fill(0)
                for (let s = 0; s < plot.shares.length; ++s) {
                    const share = plot.shares[s].share
                    const under = base.slice()
                    for (let i = 0; i < axis.points; ++i) base[i] += share[i]
                    ctx.fillStyle = plot.colourOf(plot.shares[s])
                    ctx.beginPath()
                    for (let i = 0; i < axis.points; ++i) {
                        if (i === 0) ctx.moveTo(axis.x(i, width), y(base[i]))
                        else ctx.lineTo(axis.x(i, width), y(base[i]))
                    }
                    for (let i = axis.points - 1; i >= 0; --i) ctx.lineTo(axis.x(i, width), y(under[i]))
                    ctx.closePath()
                    ctx.fill()
                }
                const font = Theme.textCaption + "px '" + Theme.fontFamily + "'"
                axis.paintFrequencies(ctx, width, height, Theme.graphGridMinor, Theme.graphAxisText, font)
                ctx.fillStyle = Theme.graphAxisText
                ctx.textAlign = "right"
                ctx.textBaseline = "middle"
                for (const part of [0, 0.5, 1]) ctx.fillText(Math.round(part * 100) + "%", axis.left - 3, y(part) + (part === 1 ? 4 : 0))
            }
        }
    }
    Row {
        id: legend
        anchors { left: parent.left; bottom: parent.bottom }
        spacing: Theme.space3
        Repeater {
            model: plot.shares
            delegate: Row {
                required property var modelData
                objectName: "balanceShareKey"
                readonly property string name: modelData.name
                spacing: 4
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8; height: 8
                    color: plot.colourOf(modelData)
                }
                Text {
                    text: modelData.name
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
        }
    }
}
