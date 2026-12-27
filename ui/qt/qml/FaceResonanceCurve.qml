// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Resonance's window on its faceplate: what the unit is taking out now,
// over frequency (20 Hz to 20 kHz, log), hanging from the 0 dB line, from the
// curves it publishes ("reduction", and "reduction_side" while the side has
// cuts of its own). The part LOW and HIGH leave alone is dimmed. No data yet
// is said in words, never drawn as "nothing to cut".
import QtQuick
import Sonora

Item {
    id: win
    required property FaceBridge face
    property bool bypassed: false
    readonly property real spanDb: 24
    readonly property var cuts: face.inserts !== null && face.inserts.panelCurveData["reduction"] !== undefined
                                ? face.inserts.panelCurveData["reduction"] : []
    readonly property var sideCuts: face.inserts !== null && face.inserts.panelCurveData["reduction_side"] !== undefined
                                    ? face.inserts.panelCurveData["reduction_side"] : []
    readonly property real deepest: {
        let d = 0
        for (let i = 0; i < cuts.length; ++i) d = Math.min(d, cuts[i])
        for (let i = 0; i < sideCuts.length; ++i) d = Math.min(d, sideCuts[i])
        return d
    }
    // The limits' places on the axis, from their knobs: 20 Hz to 10 kHz and 1 to 20 kHz, both log.
    readonly property real lowAt: face.now("low").position * Math.log(500) / Math.log(1000)
    readonly property real highAt: (Math.log(50) + face.now("high").position * Math.log(20)) / Math.log(1000)
    implicitWidth: 260
    implicitHeight: 200

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: "#0f1519"; border.color: "#050507"
    }
    Text {
        x: 8; y: 5
        text: "CUT NOW"
        color: "#9fb6c4"
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.2 }
    }
    Text {
        objectName: "faceResonanceDeepest"
        anchors { right: parent.right; rightMargin: 8 }
        y: 5
        text: win.bypassed ? "BYPASSED" : win.cuts.length < 2 ? "NO DATA"
              : (win.deepest > -0.05 ? "0.0" : win.deepest.toFixed(1)) + " dB"
        color: win.bypassed || win.cuts.length < 2 ? "#6f808b" : "#ffb02e"
        font { family: Theme.fontFamily; pixelSize: 9; features: { "tnum": 1 } }
    }

    Item {
        id: plot
        x: 8; y: 22
        width: win.width - 16; height: win.height - 40
        clip: true
        Repeater {
            model: 5   // 0, 6, 12, 18, 24 dB
            Rectangle {
                required property int index
                y: Math.min(plot.height - 1, index * plot.height / 4); width: plot.width; height: 1
                color: index === 0 ? "#5a7382" : "#1f2b33"
            }
        }
        Repeater {
            model: [100, 1000, 10000]
            Rectangle {
                required property real modelData
                x: Math.log(modelData / 20) / Math.log(1000) * plot.width; width: 1; height: plot.height
                color: "#1f2b33"
            }
        }
        // Bars, as the comb window of AS De-Hum: one a point, no canvas to repaint.
        // The stereo or mid cuts, and the side's over them in amber.
        Repeater {
            model: [{ side: false, ink: "#4fc3e8" }, { side: true, ink: "#ffb02e" }]
            Item {
                id: lane
                required property var modelData
                readonly property var points: modelData.side ? win.sideCuts : win.cuts
                anchors.fill: parent
                Repeater {
                    model: lane.points.length
                    Rectangle {
                        required property int index
                        readonly property real cut: lane.points[index] !== undefined ? -lane.points[index] : 0
                        x: index * plot.width / Math.max(1, lane.points.length)
                        width: plot.width / Math.max(1, lane.points.length) + 0.5
                        height: Math.max(0, Math.min(1, cut / win.spanDb)) * plot.height
                        color: lane.modelData.ink
                        opacity: win.bypassed ? 0.25 : 0.7
                    }
                }
            }
        }
        Rectangle {
            objectName: "faceResonanceLow"
            width: Math.max(0, win.lowAt * plot.width); height: plot.height
            color: "#0f1519"; opacity: 0.6
        }
        Rectangle {
            objectName: "faceResonanceHigh"
            x: win.highAt * plot.width; width: Math.max(0, plot.width - x); height: plot.height
            color: "#0f1519"; opacity: 0.6
        }
    }
    Repeater {
        model: [{ at: 100, name: "100" }, { at: 1000, name: "1k" }, { at: 10000, name: "10k" }]
        Text {
            required property var modelData
            x: plot.x + Math.log(modelData.at / 20) / Math.log(1000) * plot.width - width / 2
            y: win.height - 15
            text: modelData.name
            color: "#9fb6c4"
            font { family: Theme.fontFamily; pixelSize: 9 }
        }
    }
}
