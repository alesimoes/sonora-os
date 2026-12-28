// SPDX-License-Identifier: GPL-3.0-or-later
//
// The published "response" curve, 20 Hz to 20 kHz (logarithmic, as its points
// are) and +12 to -36 dB, labelled as the model's. `known` false (no frame yet,
// or every point under the scale: cab_model.h, kNoCurveDb): no line, and the
// words that say why. The scale's words stand left of and under the item.
import QtQuick
import Sonora

Item {
    id: graph
    required property FaceBridge face
    readonly property var curve: face.inserts !== null && face.inserts.panelCurveData["response"] !== undefined
                                 ? face.inserts.panelCurveData["response"] : []
    readonly property bool known: curve.some(db => db > -100)
    readonly property real dbTop: 12
    readonly property real dbBottom: -36
    function xOf(hz) { return width * Math.log10(hz / 20) / 3 }
    function yOf(db) { return height * (dbTop - db) / (dbTop - dbBottom) }

    objectName: "faceCabCurve"

    Rectangle { anchors.fill: parent; color: "#0f1114"; border.color: "#3c3f45" }
    Repeater {
        model: [12, 0, -12, -24, -36]
        Item {
            required property var modelData
            y: graph.yOf(modelData)
            Rectangle { width: graph.width; height: 1; color: parent.modelData === 0 ? "#565a63" : "#2a2d33" }
            Text {
                x: -width - 6; y: -height / 2
                text: (parent.modelData > 0 ? "+" : "") + parent.modelData
                color: "#a9a69e"
                font { family: Theme.fontFamily; pixelSize: 9 }
            }
        }
    }
    Repeater {
        model: [[20, "20"], [100, "100"], [500, "500"], [1000, "1k"], [5000, "5k"], [20000, "20k"]]
        Item {
            required property var modelData
            x: graph.xOf(modelData[0])
            Rectangle { width: 1; height: graph.height; color: "#2a2d33" }
            Text {
                x: -width / 2; y: graph.height + 4
                text: parent.modelData[1]
                color: "#a9a69e"
                font { family: Theme.fontFamily; pixelSize: 9 }
            }
        }
    }

    Canvas {
        anchors.fill: parent
        visible: graph.known
        renderTarget: Canvas.Image
        property var points: graph.curve
        onPointsChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            if (points.length < 2) return
            ctx.strokeStyle = "#e8a13a"
            ctx.lineWidth = 2
            ctx.beginPath()
            for (let i = 0; i < points.length; ++i) {
                const x = width * i / (points.length - 1)
                const y = Math.max(0, Math.min(height, graph.yOf(points[i])))
                if (i === 0) ctx.moveTo(x, y)
                else ctx.lineTo(x, y)
            }
            ctx.stroke()
        }
    }

    Text {
        anchors.right: parent.right
        anchors.rightMargin: 8
        y: 6
        text: "model response, dB"
        color: "#a9a69e"
        font { family: Theme.fontFamily; pixelSize: 9 }
    }
    Text {
        objectName: "faceCabCurveNone"
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height / 2 - 24
        visible: !graph.known
        text: graph.curve.length === 0 ? "no response read from the plug-in yet" : "no response to draw for this setup"
        color: "#d7d9de"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
}
