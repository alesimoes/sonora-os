// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's curve window: the filters and bands as they are now, from the
// "response" curve the host writes with the audio's own coefficients (20 Hz
// to 20 kHz, log, +-24 dB). No frame yet is said in words. Bypassed, the
// line is flat and dim. A dot marks each band in; dots carry no words, so
// none can cross another.
import QtQuick
import Sonora

Item {
    id: win
    required property FaceBridge face
    required property ConsoleSkin skin
    property bool bypassed: false
    readonly property var points: face.inserts !== null && face.inserts.panelCurveData["response"] !== undefined
                                  ? face.inserts.panelCurveData["response"] : []
    readonly property bool valid: points.length > 1
    readonly property real span: 24
    width: 342
    height: 76

    function yOf(db) { return height / 2 - Math.max(-span, Math.min(span, db)) / span * (height / 2 - 2) }

    Rectangle { anchors.fill: parent; radius: 3; color: win.skin.screen; border.color: win.skin.screenEdge }
    Rectangle { x: 1; y: win.height / 2; width: win.width - 2; height: 1; color: win.skin.zero }
    Repeater {
        model: [100, 1000, 10000]
        Rectangle {
            required property real modelData
            x: Math.log(modelData / 20) / Math.log(1000) * win.width; y: 1
            width: 1; height: win.height - 2
            color: win.skin.grid
        }
    }
    Canvas {
        id: line
        objectName: "faceChannelCurve"
        anchors.fill: parent
        opacity: win.bypassed ? 0.35 : 1
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            if (!win.valid) return
            ctx.strokeStyle = win.skin.curve
            ctx.lineWidth = 2
            ctx.beginPath()
            const n = win.points.length
            for (let i = 0; i < n; ++i) {
                const x = i * width / (n - 1)
                const y = win.yOf(win.bypassed ? 0 : win.points[i])
                if (i === 0) ctx.moveTo(x, y)
                else ctx.lineTo(x, y)
            }
            ctx.stroke()
        }
        Connections {
            target: win
            function onPointsChanged() { line.requestPaint() }
            function onBypassedChanged() { line.requestPaint() }
        }
        Connections {
            target: win.skin
            function onCurveChanged() { line.requestPaint() }
        }
    }
    // Where each band stands: its frequency knob's travel on the same axis.
    Repeater {
        model: [{ freq: "lf_freq", gain: "lf_gain", lo: 30, hi: 450, ink: win.skin.bandLf },
                { freq: "lmf_freq", gain: "lmf_gain", lo: 200, hi: 2500, ink: win.skin.bandLmf },
                { freq: "hmf_freq", gain: "hmf_gain", lo: 600, hi: 7000, ink: win.skin.bandHmf },
                { freq: "hf_freq", gain: "hf_gain", lo: 1500, hi: 16000, ink: win.skin.bandHf }]
        Rectangle {
            required property var modelData
            readonly property real hz: modelData.lo * Math.pow(modelData.hi / modelData.lo, win.face.now(modelData.freq).position)
            // The gain knob's travel ends where the EQ type does.
            readonly property real reach: win.face.now("eq_type").step === 1 ? 18 : 15
            readonly property real db: reach * (2 * win.face.now(modelData.gain).position - 1)
            visible: win.valid && !win.bypassed && win.face.now("eq_in").step === 1
            x: Math.log(hz / 20) / Math.log(1000) * win.width - 3
            y: win.yOf(db) - 3
            width: 6; height: 6; radius: 3
            color: modelData.ink
            border.color: win.skin.ink
        }
    }
    Text {
        objectName: "faceChannelNoData"
        visible: !win.valid
        x: 8; y: 6
        text: "NO DATA"
        color: win.skin.screenInk
        font { family: Theme.fontFamily; pixelSize: 9 }
    }
}
