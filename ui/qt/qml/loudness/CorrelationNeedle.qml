// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Loudness phase meter: a needle over a -1 .. +1 scale (+1 mono on the
// right, 0 wide stereo in the middle, -1 out of phase on the left, the red
// zone under 0), and beside it the last minute of the same reading as a trace
// with the alarm threshold drawn across. The needle is the model's
// 300 ms-integrated value; a value above 1 is "none yet" and parks the needle
// on its stop with a dash, never in the middle, which would read as "wide".
import QtQuick
import Sonora

Item {
    id: meter
    property double value: 2          // -1 .. +1; above 1 = no reading
    property bool valid: false
    property var history: []          // oldest first, one value per stepSec
    property double spanSec: 60
    property double stepSec: 0.25      // the time between two history values
    property double threshold: 0
    property int tick: 0
    property color ink: "#aeb5ae"
    readonly property bool reading: valid && value <= 1.0
    readonly property real needleDeg: reading ? 62 * Math.max(-1, Math.min(1, value)) : -76
    implicitHeight: 104

    onHistoryChanged: trace.requestPaint()
    onTickChanged: trace.requestPaint()
    onThresholdChanged: trace.requestPaint()

    // --- the dial ----------------------------------------------------------------
    Item {
        id: dial
        objectName: "correlationDial"
        width: Math.min(150, meter.width * 0.4)
        height: meter.height
        Rectangle {
            anchors { fill: parent; margins: 1 }
            radius: 4
            color: "#d9d4bf"
            border.color: "#000000"
        }
        Canvas {
            objectName: "correlationScale"
            anchors { fill: parent; margins: 1 }
            renderTarget: Canvas.Image
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const px = width / 2, py = height - 8, r = height - 24
                const at = (v) => (-90 + 62 * v) * Math.PI / 180
                // The red zone: out of phase.
                ctx.strokeStyle = "#b5382d"; ctx.lineWidth = 5
                ctx.beginPath(); ctx.arc(px, py, r, at(-1), at(0)); ctx.stroke()
                ctx.strokeStyle = "#2a2c2e"; ctx.lineWidth = 1.5
                ctx.beginPath(); ctx.arc(px, py, r - 5, at(-1), at(1)); ctx.stroke()
                for (let i = -4; i <= 4; ++i) {
                    const v = i / 4, a = at(v), major = (i % 2 === 0)
                    const r0 = r - (major ? 12 : 9)
                    ctx.beginPath()
                    ctx.moveTo(px + Math.cos(a) * (r - 5), py + Math.sin(a) * (r - 5))
                    ctx.lineTo(px + Math.cos(a) * r0, py + Math.sin(a) * r0)
                    ctx.stroke()
                }
            }
        }
        Repeater {
            model: [{ v: -1, t: "-1" }, { v: 0, t: "0" }, { v: 1, t: "+1" }]
            Text {
                required property var modelData
                readonly property real a: (-90 + 62 * modelData.v) * Math.PI / 180
                x: dial.width / 2 + Math.cos(a) * (dial.height - 46) - width / 2
                y: dial.height - 8 + Math.sin(a) * (dial.height - 46) - height / 2
                text: modelData.t
                color: "#2a2c2e"
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
            }
        }
        Text {
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 5 }
            text: "CORRELATION"
            color: "#2a2c2e"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 1.2; weight: Font.DemiBold }
        }
        // The needle turns about the hub at the foot of the dial.
        Rectangle {
            id: needle
            objectName: "correlationNeedle"
            x: dial.width / 2 - 1; width: 2
            height: dial.height - 30
            y: dial.height - 8 - height
            color: meter.reading && meter.value < 0 ? "#b5382d" : "#1a1c1d"
            transformOrigin: Item.Bottom
            rotation: meter.needleDeg
            Behavior on rotation { NumberAnimation { duration: 90 } }
        }
        Rectangle { x: dial.width / 2 - 5; y: dial.height - 13; width: 10; height: 10; radius: 5; color: "#1a1c1d" }
        Text {
            objectName: "correlationValue"
            anchors { right: parent.right; rightMargin: Theme.space2; bottom: parent.bottom; bottomMargin: 2 }
            text: meter.reading ? (meter.value > 0 ? "+" : "") + meter.value.toFixed(2) : "--"
            color: "#2a2c2e"
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold; features: { "tnum": 1 } }
        }
    }

    // --- the last minute ---------------------------------------------------------
    Item {
        id: traceBox
        anchors { left: dial.right; leftMargin: Theme.space3; right: parent.right; top: parent.top; bottom: parent.bottom }
        Rectangle { anchors.fill: parent; radius: 3; color: "#0b0d0e"; border.color: "#000000" }
        Canvas {
            id: trace
            objectName: "correlationTrace"
            anchors { fill: parent; margins: 1 }
            renderTarget: Canvas.Image
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const w = width, h = height
                const yOf = (v) => (1 - (v + 1) / 2) * (h - 10) + 5
                ctx.strokeStyle = "#1e2a22"; ctx.lineWidth = 1
                ctx.beginPath()
                for (const g of [1, 0.5, 0, -0.5, -1]) { ctx.moveTo(0, yOf(g)); ctx.lineTo(w, yOf(g)) }
                ctx.stroke()
                ctx.strokeStyle = "#5a8a64"
                ctx.beginPath(); ctx.moveTo(0, yOf(0)); ctx.lineTo(w, yOf(0)); ctx.stroke()
                // The alarm threshold.
                ctx.strokeStyle = "#b5382d"
                ctx.beginPath()
                for (let x = 0; x < w; x += 7) { ctx.moveTo(x, yOf(meter.threshold)); ctx.lineTo(x + 4, yOf(meter.threshold)) }
                ctx.stroke()
                const hist = meter.history
                if (!meter.valid || hist.length < 2) return
                // Newest at the right edge; a short history leaves the left empty.
                const per = w * meter.stepSec / meter.spanSec
                ctx.strokeStyle = "#7fe08a"; ctx.lineWidth = 1.5
                ctx.beginPath()
                let pen = false
                for (let i = 0; i < hist.length; ++i) {
                    const v = hist[i]
                    if (!(v <= 1.0)) { pen = false; continue }
                    const x = w - (hist.length - 1 - i) * per
                    if (!pen) { ctx.moveTo(x, yOf(v)); pen = true } else ctx.lineTo(x, yOf(v))
                }
                ctx.stroke()
            }
        }
        Text {
            anchors { left: parent.left; leftMargin: 4; bottom: parent.bottom; bottomMargin: 1 }
            text: "-" + Math.round(meter.spanSec) + " s"
            color: "#6c726c"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
        Text {
            anchors { right: parent.right; rightMargin: 4; bottom: parent.bottom; bottomMargin: 1 }
            text: "now"
            color: "#6c726c"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
        Text {
            anchors { right: parent.right; rightMargin: 4; top: parent.top; topMargin: 1 }
            text: "+1 mono   -1 out of phase"
            color: "#6c726c"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
        }
    }
}
