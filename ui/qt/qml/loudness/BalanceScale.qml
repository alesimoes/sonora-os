// SPDX-License-Identifier: GPL-3.0-or-later
//
// The frequency axis the Reference view's plots share (ADR-0419): the grid's
// 109 points, 30 * 2^(i/12) Hz, evenly spaced, so the axis is logarithmic.
import QtQuick

QtObject {
    readonly property int points: 109
    readonly property real left: 40
    readonly property real right: 8
    readonly property var ticks: [
        { hz: 40, text: "40" }, { hz: 60, text: "60" }, { hz: 100, text: "100" }, { hz: 200, text: "200" },
        { hz: 400, text: "400" }, { hz: 700, text: "700" }, { hz: 1000, text: "1k" }, { hz: 2000, text: "2k" },
        { hz: 4000, text: "4k" }, { hz: 6000, text: "6k" }, { hz: 10000, text: "10k" }]

    function step(width) { return (width - left - right) / (points - 1) }
    function x(point, width) { return left + point * step(width) }
    function pointOf(hz) { return 12 * Math.log(hz / 30) / Math.LN2 }

    // Vertical lines and their frequencies, under a plot `height` high.
    function paintFrequencies(ctx, width, height, line, text, font) {
        ctx.strokeStyle = line
        ctx.fillStyle = text
        ctx.font = font
        ctx.textAlign = "center"
        ctx.textBaseline = "bottom"
        for (let i = 0; i < ticks.length; ++i) {
            const at = Math.round(x(pointOf(ticks[i].hz), width)) + 0.5
            ctx.beginPath(); ctx.moveTo(at, 0); ctx.lineTo(at, height - 14); ctx.stroke()
            ctx.fillText(ticks[i].text, at, height - 1)
        }
    }
}
