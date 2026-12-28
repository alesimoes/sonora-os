// SPDX-License-Identifier: GPL-3.0-or-later
//
// The response drawer of AS Console EQ: the published response curve (computed
// from the same coefficients as the audio) with a marker per band, four
// readouts and the two level ladders. Axis numbers sit outside the plot so the
// curve can never run through them; markers that would touch are stacked.
import QtQuick
import Sonora

Rectangle {
    id: drawer
    required property FaceBridge face
    required property ConsoleSkin skin
    property bool bypassed: false
    readonly property real plotX: 44
    readonly property real plotW: 362
    readonly property real plotY: 38
    readonly property real plotH: 248
    readonly property real rangeDb: 24

    objectName: "faceConsoleResponse"
    width: 420; height: 544
    radius: 3
    color: skin.drawer
    border.color: skin.drawerEdge

    component Word: Text {
        required property ConsoleSkin skin
        color: skin.drawerInk
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 0.6 }
    }

    readonly property var curve: face.inserts !== null && face.inserts.panelCurveData["response"] !== undefined
                                 ? face.inserts.panelCurveData["response"] : []
    function xOfHz(hz) { return plotX + plotW * Math.log(hz / 20) / Math.log(1000) }
    function yOfDb(db) { return plotY + plotH * (0.5 - Math.max(-rangeDb, Math.min(rangeDb, db)) / (2 * rangeDb)) }
    function dbAt(hz) {
        if (curve.length < 2) return 0
        const i = Math.round((curve.length - 1) * Math.log(hz / 20) / Math.log(1000))
        return curve[Math.max(0, Math.min(curve.length - 1, i))]
    }
    function optionText(key) { return face.has(key) ? face.now(key).text : "" }

    // The markers of the bands that are in, moved apart where two would touch.
    readonly property var markers: {
        const freqs = { hpf_freq: [0, 50, 80, 160, 300], low_freq: [0, 35, 60, 110, 220],
                        mid_freq: [0, 360, 700, 1600, 3200, 4800, 7200], high_freq: [8000, 10000, 12000, 16000] }
        const out = []
        const list = [["HP", "hpf_freq", skin.bandHp], ["L", "low_freq", skin.bandLf], ["M", "mid_freq", skin.bandHmf],
                      ["H", "high_freq", skin.bandHf]]
        for (const each of list) {
            const hz = face.has(each[1]) ? freqs[each[1]][Math.max(0, face.now(each[1]).step)] : 0
            if (!hz) continue
            const x = xOfHz(hz)
            // Inside the plot, so a marker never covers the axis numbers.
            let y = Math.max(plotY + 9, Math.min(plotY + plotH - 9, yOfDb(dbAt(hz))))
            for (let turn = 0; turn < 8; ++turn) {
                if (!out.some(o => Math.abs(o.x - x) < 19 && Math.abs(o.y - y) < 19)) break
                y = y - 20 > plotY + 9 ? y - 20 : y + 40
            }
            out.push({ tag: each[0], x: x, y: y, colour: each[2] })
        }
        return out
    }

    Word { skin: drawer.skin; x: 14; y: 14; text: "RESPONSE"; font.letterSpacing: 1.6 }

    Rectangle {
        x: drawer.plotX; y: drawer.plotY; width: drawer.plotW; height: drawer.plotH
        color: drawer.skin.screen
        border.color: drawer.skin.screenEdge
    }
    Repeater {
        model: [12, 0, -12]
        Item {
            required property var modelData
            Rectangle {
                x: drawer.plotX; y: drawer.yOfDb(modelData); width: drawer.plotW; height: 1
                color: modelData === 0 ? drawer.skin.zero : drawer.skin.grid
            }
            Word { skin: drawer.skin;
                x: drawer.plotX - 6 - width; y: drawer.yOfDb(modelData) - height / 2
                text: (modelData > 0 ? "+" : "") + modelData
                font.weight: Font.Normal
            }
        }
    }
    Repeater {
        model: [[100, "100"], [1000, "1k"], [10000, "10k"]]
        Item {
            required property var modelData
            Rectangle {
                x: drawer.xOfHz(modelData[0]); y: drawer.plotY; width: 1; height: drawer.plotH
                color: drawer.skin.grid
            }
            Word { skin: drawer.skin;
                x: drawer.xOfHz(modelData[0]) - width / 2; y: drawer.plotY + drawer.plotH + 4
                text: modelData[1]
                font.weight: Font.Normal
            }
        }
    }
    Canvas {
        id: trace
        objectName: "faceConsoleCurve"
        x: drawer.plotX; y: drawer.plotY; width: drawer.plotW; height: drawer.plotH
        opacity: drawer.bypassed ? 0.35 : 1
        readonly property color stroke: drawer.skin.curve
        onStrokeChanged: requestPaint()
        Connections {
            target: drawer
            function onCurveChanged() { trace.requestPaint() }
            function onBypassedChanged() { trace.requestPaint() }
        }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const c = drawer.curve
            const flat = drawer.bypassed || c.length < 2
            ctx.strokeStyle = stroke
            ctx.lineWidth = 2
            ctx.beginPath()
            const n = flat ? 2 : c.length
            for (let i = 0; i < n; ++i) {
                const x = width * i / (n - 1)
                const y = drawer.yOfDb(flat ? 0 : c[i]) - drawer.plotY
                if (i === 0) ctx.moveTo(x, y)
                else ctx.lineTo(x, y)
            }
            ctx.stroke()
        }
    }
    Repeater {
        model: drawer.markers
        Rectangle {
            required property var modelData
            objectName: "faceConsoleMarker_" + modelData.tag
            x: modelData.x - 9; y: modelData.y - 9
            width: 18; height: 18; radius: 9
            color: drawer.skin.drawer
            border.color: modelData.colour
            border.width: 2
            Word { skin: drawer.skin; anchors.centerIn: parent; text: parent.modelData.tag; font.letterSpacing: 0 }
        }
    }

    // What each band is set to.
    Repeater {
        model: [
            { name: "HIGH", freq: "high_freq", gain: "high_gain", q: "high_q" },
            { name: "MID", freq: "mid_freq", gain: "mid_gain", q: "mid_q" },
            { name: "LOW", freq: "low_freq", gain: "low_gain", q: "low_q" },
            { name: "HIGH PASS", freq: "hpf_freq", gain: "", q: "hpf_q" }
        ]
        Rectangle {
            id: box
            required property int index
            required property var modelData
            x: 14 + index * 99; y: 312
            width: 95; height: 72; radius: 3
            color: drawer.skin.well
            Word { skin: drawer.skin; anchors.horizontalCenter: parent.horizontalCenter; y: 6; text: box.modelData.name; font.pixelSize: 8 }
            Word { skin: drawer.skin;
                anchors.horizontalCenter: parent.horizontalCenter; y: 20
                text: drawer.optionText(box.modelData.freq)
                font.pixelSize: 12
            }
            Word { skin: drawer.skin;
                anchors.horizontalCenter: parent.horizontalCenter; y: 39
                text: box.modelData.gain === "" ? "18 dB/oct" : drawer.optionText(box.modelData.gain)
                color: "#f2b33d"
            }
            Word { skin: drawer.skin;
                anchors.horizontalCenter: parent.horizontalCenter; y: 55
                text: "Q " + drawer.optionText(box.modelData.q)
                font.weight: Font.Normal
            }
        }
    }

    Word { skin: drawer.skin; x: 14; y: 398; text: "TRANSFORMER"; font.letterSpacing: 1.6 }
    Repeater {
        model: [{ label: "IN", kind: "input", y: 424 }, { label: "OUT", kind: "output", y: 448 }]
        Item {
            id: row
            required property var modelData
            readonly property var reading: drawer.face.meter(modelData.kind)
            y: modelData.y
            Word { skin: drawer.skin; x: 14; y: 0; text: row.modelData.label }
            FaceLadder {
                objectName: "faceConsoleLadder_" + row.modelData.kind
                x: 46; y: 0
                vertical: false
                segments: 34
                floorDb: -60; ceilDb: 0
                ink: drawer.skin.drawerInk
                value: row.reading.value
                valid: row.reading.valid === true && !drawer.bypassed
            }
        }
    }
    Word { skin: drawer.skin; x: 14; y: 512; text: "Alt-click resets, Ctrl fine, double-click types"; font.weight: Font.Normal }
}
