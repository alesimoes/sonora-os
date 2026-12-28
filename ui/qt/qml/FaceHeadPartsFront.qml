// SPDX-License-Identifier: GPL-3.0-or-later
//
// The front of a head: a cloth or metal texture in a framed rectangle, painted
// once. `kind` is mesh, lattice, weave or tread; any other is plain.
import QtQuick
import Sonora

Rectangle {
    id: front
    property string kind: "mesh"
    property color back: "#0c0c0d"
    property color mesh: "#3a3b3e"
    property color trim: "#9fa2a8"

    color: back
    radius: 6
    border.color: trim
    border.width: 3

    Canvas {
        anchors { fill: parent; margins: front.border.width }
        renderTarget: Canvas.Image
        readonly property string look: front.kind + front.mesh
        onLookChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = front.mesh
            ctx.strokeStyle = front.mesh
            const tile = (w, h, draw) => {
                for (let y = 0; y < height; y += h)
                    for (let x = 0; x < width; x += w) draw(x, y)
            }
            const dot = (x, y, r) => { ctx.beginPath(); ctx.ellipse(x - r, y - r, 2 * r, 2 * r); ctx.fill() }
            if (front.kind === "mesh") {
                tile(8, 8, (x, y) => { dot(x + 2, y + 2, 1.7); dot(x + 6, y + 6, 1.7) })
            } else if (front.kind === "lattice") {
                ctx.lineWidth = 3
                tile(26, 18, (x, y) => {
                    ctx.beginPath()
                    ctx.moveTo(x, y + 9); ctx.lineTo(x + 13, y); ctx.lineTo(x + 26, y + 9)
                    ctx.lineTo(x + 13, y + 18); ctx.closePath(); ctx.stroke()
                })
            } else if (front.kind === "weave") {
                tile(10, 10, (x, y) => {
                    ctx.fillRect(x, y + 1.5, 5, 2); ctx.fillRect(x + 5, y + 6.5, 5, 2)
                    ctx.fillRect(x + 6.5, y, 2, 5); ctx.fillRect(x + 1.5, y + 5, 2, 5)
                })
            } else if (front.kind === "tread") {
                // Short raised bars turned alternately.
                const bar = (x, y, turn) => {
                    ctx.save(); ctx.translate(x, y); ctx.rotate(turn * Math.PI / 4)
                    ctx.fillRect(-8, -2, 16, 4); ctx.restore()
                }
                tile(36, 36, (x, y) => {
                    bar(x + 9, y + 9, 1); bar(x + 27, y + 9, -1); bar(x + 9, y + 27, -1); bar(x + 27, y + 27, 1)
                })
            }
        }
    }
}
