// SPDX-License-Identifier: GPL-3.0-or-later
//
// The compact view of a console unit on its mixer strip (docs/design/
// console-channel section 7): the response curve, then for AS Channel a chip
// a section (a click switches it; FLT opens the face), the gain reduction and the order; for AS
// Console EQ its four settings. A click anywhere else opens the full face.
// The filters have no switch of their own: their chip says whether one is in
// and, clicked, opens the face they are set on.
import QtQuick
import Sonora

Rectangle {
    id: view
    required property InsertModel inserts
    required property int stripIndex
    property var unit: null
    readonly property bool channel: unit !== null && unit.kind === "channel"
    readonly property bool sounding: unit !== null && unit.active && !unit.bypass

    implicitHeight: 98
    radius: 3
    color: Theme.sunken
    border.color: Theme.borderSubtle

    ConsoleSkin { id: skin; modern: view.inserts.consoleModern }

    function value(key) {
        return unit !== null && unit.values[key] !== undefined ? unit.values[key] : ({ text: "", position: 0, step: -1 })
    }
    function filtersIn() { return value("hpf_freq").position >= 0.0648 || value("lpf_freq").position <= 0.9342 }
    // "3.2 kHz" as "3k2", "110 Hz" as "110".
    function shortHz(text) {
        const k = /^([0-9]+)(?:\.([0-9]))? kHz$/.exec(text)
        if (k !== null) return k[1] + "k" + (k[2] !== undefined && k[2] !== "0" ? k[2] : "")
        return text.replace(" Hz", "")
    }
    function gain(key) { return value(key).text.replace(" dB", "") }
    readonly property var rows: unit === null || channel ? [] : [
        { name: "HIGH", text: gain("high_gain") },
        { name: value("mid_freq").step === 0 ? "MID" : shortHz(value("mid_freq").text),
          text: value("mid_freq").step === 0 ? "off" : gain("mid_gain") },
        { name: value("low_freq").step === 0 ? "LOW" : shortHz(value("low_freq").text),
          text: value("low_freq").step === 0 ? "off" : gain("low_gain") },
        { name: "HP", text: value("hpf_freq").step === 0 ? "off" : shortHz(value("hpf_freq").text) }]

    MouseArea {
        objectName: "stripUnitOpen_" + view.stripIndex
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: view.inserts.openPanel(view.stripIndex, view.unit.slot)
    }

    Rectangle {
        x: 3; y: 3; width: view.width - 6; height: 34; radius: 3
        color: skin.screen
        border.color: skin.screenEdge
        Rectangle { x: 1; y: parent.height / 2; width: parent.width - 2; height: 1; color: skin.zero }
        Canvas {
            id: line
            objectName: "stripUnitCurve_" + view.stripIndex
            anchors { fill: parent; margins: 1 }
            opacity: view.sounding ? 1 : 0.35
            readonly property var points: view.unit !== null ? view.unit.curve : []
            readonly property color ink: skin.curve
            onPointsChanged: requestPaint()
            onInkChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                if (points.length < 2) return
                ctx.strokeStyle = ink
                ctx.lineWidth = 1.5
                ctx.beginPath()
                for (let i = 0; i < points.length; ++i) {
                    const db = view.sounding ? Math.max(-24, Math.min(24, points[i])) : 0
                    const px = i * width / (points.length - 1)
                    const py = height / 2 - db / 24 * (height / 2 - 1)
                    if (i === 0) ctx.moveTo(px, py)
                    else ctx.lineTo(px, py)
                }
                ctx.stroke()
            }
        }
        Text {
            visible: line.points.length < 2
            anchors.centerIn: parent
            text: "NO DATA"
            color: skin.screenInk
            font { family: Theme.fontFamily; pixelSize: 9 }
        }
    }

    Repeater {
        model: view.channel ? [{ name: "FLT", key: "" }, { name: "EQ", key: "eq_in" },
                               { name: "CMP", key: "comp_in" }, { name: "GTE", key: "gate_in" }] : []
        Rectangle {
            id: chip
            required property int index
            required property var modelData
            readonly property bool on: modelData.key === "" ? view.filtersIn() : view.value(modelData.key).step === 1
            objectName: "stripUnitChip_" + view.stripIndex + "_" + modelData.name
            x: 3 + (index % 2) * (width + 2)
            y: 40 + Math.floor(index / 2) * 17
            width: (view.width - 8) / 2
            height: 15
            radius: 2
            color: on ? Theme.raised : Theme.panel
            border.color: Theme.borderSubtle
            Rectangle {
                x: 3; width: 3; height: 9; radius: 1
                anchors.verticalCenter: parent.verticalCenter
                color: !chip.on ? Theme.borderStrong : chip.modelData.key === "" ? skin.capFilter : Theme.accent
            }
            Text {
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: 3
                text: chip.modelData.name
                color: chip.on ? Theme.text : Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (chip.modelData.key === "") view.inserts.openPanel(view.stripIndex, view.unit.slot)
                    else view.inserts.toggleStripSection(view.stripIndex, view.unit.slot, chip.modelData.key)
                }
            }
            Hint { text: chip.modelData.key === "" ? "Click to set the filters" : "" }
        }
    }

    Item {
        visible: view.channel
        x: 3; y: 74; width: view.width - 6; height: 10
        Text {
            id: grWord
            text: "GR"
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: 8.5; weight: Font.Bold }
        }
        Rectangle {
            x: 18; y: 2; width: parent.width - 18; height: 6
            visible: view.channel && view.sounding && view.unit.grValid
            color: Theme.meterWell
            Rectangle {
                objectName: "stripUnitGr_" + view.stripIndex
                anchors.right: parent.right
                height: parent.height
                width: parent.width * Math.max(0, Math.min(1, view.unit !== null ? view.unit.gr / 20 : 0))
                color: Theme.caution
            }
        }
        Text {
            x: 18
            anchors.verticalCenter: parent.verticalCenter
            visible: view.channel && (!view.sounding || !view.unit.grValid)
            text: "no data"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: 8 }
        }
    }
    Text {
        objectName: "stripUnitOrder_" + view.stripIndex
        visible: view.channel
        anchors.horizontalCenter: parent.horizontalCenter
        y: 85
        text: view.value("order").step === 1 ? "EQ › DYN" : "DYN › EQ"
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
    }

    Repeater {
        model: view.rows
        Item {
            id: row
            required property int index
            required property var modelData
            x: 5; y: 41 + index * 13; width: view.width - 10; height: 12
            opacity: view.sounding && view.value("eq_in").step === 1 ? 1 : 0.45
            Text {
                text: row.modelData.name
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: 8.5; weight: Font.Bold }
            }
            Text {
                anchors.right: parent.right
                text: row.modelData.text
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; features: { "tnum": 1 } }
            }
        }
    }
}
