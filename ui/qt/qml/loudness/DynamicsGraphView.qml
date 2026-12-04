// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Loudness dynamics graph: the short-term loudness (green, left scale,
// LUFS, the target as a white line with its tolerance band) and the running
// loudness range (amber, right scale, LU) against time, the newest at the
// right edge. Together they say whether the programme sits on target and how
// much it moves. Nothing measured yet leaves the well empty with a dash.
import QtQuick
import Sonora

Item {
    id: view
    property var shortTerm: []        // LUFS, oldest first, one per stepSec; -200 = none
    property var range: []            // LU, oldest first, same step; negative = none
    property double stepSec: 1
    property double target: -23
    property double tolerance: 1
    property bool valid: false
    property int tick: 0
    property color ink: "#aeb5ae"
    // The scale: 18 LU under the target to 9 over, as the histogram's bars.
    readonly property double lufsLo: target - 18
    readonly property double lufsHi: target + 9
    readonly property double luMax: 20
    readonly property double spanSec: Math.max(60, Math.max(shortTerm.length, range.length) * stepSec)
    readonly property bool hasData: valid && Math.max(shortTerm.length, range.length) > 1
    implicitHeight: 110

    onShortTermChanged: canvas.requestPaint()
    onRangeChanged: canvas.requestPaint()
    onTickChanged: canvas.requestPaint()
    onTargetChanged: canvas.requestPaint()
    onValidChanged: canvas.requestPaint()

    PlateLabel {
        id: title
        x: Theme.space2; y: 0
        text: "Dynamics over time"
        ink: view.ink
    }
    Row {
        anchors { right: parent.right; top: parent.top; rightMargin: Theme.space2 }
        spacing: Theme.space3
        Text {
            text: "short-term LUFS"
            color: "#7fe08a"
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        Text {
            text: "range LU"
            color: "#ffb347"
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }
    Rectangle {
        id: well
        anchors { left: parent.left; right: parent.right; top: title.bottom; bottom: parent.bottom; topMargin: 2 }
        radius: 3
        color: "#0b0d0e"
        border.color: "#000000"
        Canvas {
            id: canvas
            objectName: "dynamicsCanvas"
            anchors { fill: parent; margins: 1; leftMargin: 34; rightMargin: 26; bottomMargin: 12 }
            renderTarget: Canvas.Image
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const w = width, h = height
                const yL = (v) => h - Math.max(0, Math.min(1, (v - view.lufsLo) / (view.lufsHi - view.lufsLo))) * h
                const yR = (v) => h - Math.max(0, Math.min(1, v / view.luMax)) * h
                ctx.fillStyle = Qt.rgba(Theme.toneWithin.r, Theme.toneWithin.g, Theme.toneWithin.b, 0.16)
                ctx.fillRect(0, yL(view.target + view.tolerance), w, yL(view.target - view.tolerance) - yL(view.target + view.tolerance))
                ctx.strokeStyle = "#1e2a22"; ctx.lineWidth = 1
                ctx.beginPath()
                for (let i = 0; i <= 4; ++i) { ctx.moveTo(0, h * i / 4); ctx.lineTo(w, h * i / 4) }
                ctx.stroke()
                ctx.strokeStyle = "#e8ece6"; ctx.lineWidth = 1
                ctx.beginPath(); ctx.moveTo(0, yL(view.target)); ctx.lineTo(w, yL(view.target)); ctx.stroke()
                if (!view.hasData) return
                const per = w * view.stepSec / view.spanSec
                const series = (values, yOf, colour, none) => {
                    ctx.strokeStyle = colour; ctx.lineWidth = 1.5
                    ctx.beginPath()
                    let pen = false
                    for (let i = 0; i < values.length; ++i) {
                        const v = values[i]
                        if (none(v)) { pen = false; continue }
                        const x = w - (values.length - 1 - i) * per
                        if (!pen) { ctx.moveTo(x, yOf(v)); pen = true } else ctx.lineTo(x, yOf(v))
                    }
                    ctx.stroke()
                }
                series(view.shortTerm, yL, "#7fe08a", (v) => !(v > -199))
                series(view.range, yR, "#ffb347", (v) => !(v >= 0))
            }
        }
        // The left scale (LUFS) and the right scale (LU).
        Repeater {
            model: 5
            Text {
                required property int index
                x: 2
                y: 1 + (well.height - 14) * index / 4 - height / 2 + 4
                width: 30
                horizontalAlignment: Text.AlignRight
                text: (view.lufsHi - (view.lufsHi - view.lufsLo) * index / 4).toFixed(0)
                color: "#6c726c"
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 } }
            }
        }
        Repeater {
            model: 5
            Text {
                required property int index
                anchors.right: parent.right; anchors.rightMargin: 2
                y: 1 + (well.height - 14) * index / 4 - height / 2 + 4
                width: 22
                text: (view.luMax - view.luMax * index / 4).toFixed(0)
                color: "#8a6a3a"
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 } }
            }
        }
        Text {
            anchors { left: parent.left; leftMargin: 36; bottom: parent.bottom; bottomMargin: 0 }
            text: "-" + (view.spanSec >= 120 ? Math.round(view.spanSec / 60) + " min" : Math.round(view.spanSec) + " s")
            color: "#6c726c"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
        Text {
            anchors { right: parent.right; rightMargin: 28; bottom: parent.bottom }
            text: "now"
            color: "#6c726c"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
        Text {
            anchors.centerIn: parent
            visible: !view.hasData
            text: "--"
            color: "#4a5a4e"
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle }
        }
    }
}
