// SPDX-License-Identifier: GPL-3.0-or-later
//
// The crossover strip of a banded plug-in (docs/design/multiband-faceplate.md
// section 3.1): 20 Hz to 20 kHz on a log axis, the active bands as coloured
// regions low to high, each named with its range, the plug-in's own
// response curve over them, and one draggable handle per crossover. Only the
// active bands have a region and only their crossovers a handle; a hidden
// band has no object at all.
//
// The curve is the plug-in's (a frame at a time); with none yet the plot says
// so instead of drawing a flat line that would read as a response.
import QtQuick
import Sonora

Item {
    id: strip
    required property var inserts
    readonly property var bands: inserts.panelBands
    // The column under the pointer, outlined here; -1 none.
    property int hovered: -1
    readonly property int count: bands.active === true ? bands.columns.length : 0
    readonly property int crossings: bands.active === true ? bands.crossovers.length : 0
    readonly property bool anySolo: bands.active === true && bands.columns.some(c => c.solo.on === true)
    readonly property var curveInfo: bands.active === true && bands.curve !== undefined ? bands.curve : ({})
    readonly property var curve: curveInfo.id !== undefined && inserts.panelCurveData[curveInfo.id] !== undefined
                                 ? inserts.panelCurveData[curveInfo.id] : []

    objectName: "bandStrip"
    height: Theme.bandStripHeight

    // A delegate can be asked once more for an entry that has just gone (a
    // band count that fell); it gets an empty one for that moment.
    readonly property var emptyColumn: ({ slot: 0, name: "", span: "", loFraction: 0, hiFraction: 0,
                                          solo: {}, bypass: {}, knobs: [] })
    readonly property var emptyCrossover: ({ fraction: 0, text: "", name: "" })
    function columnAt(i) { const c = (bands.columns ?? [])[i]; return c !== undefined ? c : emptyColumn }
    function crossoverAt(i) { const c = (bands.crossovers ?? [])[i]; return c !== undefined ? c : emptyCrossover }
    function colourOf(column) { return Theme.bandColours[column.slot] }
    function alpha(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }
    function xOf(fraction) { return fraction * strip.width }
    // The pill of crossover i drops to the names row when it would touch the
    // pill of the one before it.
    function pillUp(i) {
        if (i === 0) return false
        const a = crossoverAt(i - 1), b = crossoverAt(i)
        if (!(strip.xOf(b.fraction) - strip.xOf(a.fraction) < 76)) return false
        return !pillUp(i - 1)
    }

    Rectangle {
        id: plot
        objectName: "bandPlot"
        y: 16
        width: parent.width
        height: Theme.bandPlotHeight
        radius: Theme.radius
        color: Theme.sunken
        border.color: Theme.borderSubtle
        clip: true

        Repeater {
            model: strip.count
            Item {
                id: region
                required property int index
                readonly property var column: strip.columnAt(index)
                readonly property color hue: strip.colourOf(column)
                readonly property bool bypassed: column.bypass.on === true
                readonly property bool soloed: column.solo.on === true
                objectName: "bandRegion_" + index
                x: strip.xOf(column.loFraction)
                width: strip.xOf(column.hiFraction) - x
                height: plot.height
                Rectangle {
                    anchors.fill: parent
                    color: region.bypassed ? strip.alpha(Theme.raised, 0.5)
                           : strip.alpha(region.hue, region.soloed ? Theme.bandFillSoloAlpha : Theme.bandFillAlpha)
                    border.width: strip.hovered === region.index ? 1 : 0
                    border.color: region.hue
                }
                Rectangle {
                    visible: !region.bypassed
                    width: parent.width
                    height: 2
                    color: region.hue
                }
            }
        }

        Repeater {
            model: [100, 1000, 10000]
            Rectangle {
                required property var modelData
                x: strip.width * Math.log(modelData / 20) / Math.log(1000)
                width: 1
                height: plot.height
                color: Theme.graphGridMajor
            }
        }

        // The response, with the same hue under each band's part of it.
        Canvas {
            id: canvas
            objectName: "bandCurve"
            anchors.fill: parent
            renderTarget: Canvas.Image
            visible: strip.curve.length > 1
            onWidthChanged: requestPaint()
            Connections {
                target: strip
                function onCurveChanged() { canvas.requestPaint() }
                function onBandsChanged() { canvas.requestPaint() }
            }
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const pts = strip.curve
                if (!pts || pts.length < 2 || strip.count === 0) return
                const lo = strip.curveInfo.yMin, hi = strip.curveInfo.yMax
                const h = height, w = width
                const yOf = (db) => h - (Math.max(lo, Math.min(hi, db)) - lo) / (hi - lo) * h
                const xAt = (i) => w * i / (pts.length - 1)
                for (const c of (strip.bands.columns ?? [])) {
                    const x0 = strip.xOf(c.loFraction), x1 = strip.xOf(c.hiFraction)
                    ctx.beginPath()
                    ctx.moveTo(x0, h)
                    for (let i = 0; i < pts.length; ++i) {
                        const x = xAt(i)
                        if (x >= x0 && x <= x1) ctx.lineTo(x, yOf(pts[i]))
                    }
                    ctx.lineTo(x1, h)
                    ctx.closePath()
                    const hue = strip.colourOf(c)
                    ctx.fillStyle = Qt.rgba(hue.r, hue.g, hue.b, Theme.bandFillAlpha)
                    ctx.fill()
                }
                ctx.beginPath()
                for (let i = 0; i < pts.length; ++i) {
                    if (i === 0) ctx.moveTo(xAt(i), yOf(pts[i]))
                    else ctx.lineTo(xAt(i), yOf(pts[i]))
                }
                ctx.lineWidth = 2
                ctx.strokeStyle = Theme.graphCurveSum
                ctx.stroke()
            }
        }
        Text {
            objectName: "bandCurveWaiting"
            anchors.centerIn: parent
            visible: strip.curve.length < 2
            text: "waiting for the plug-in"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    // Names row: each region's name and span; the name alone when the span
    // does not fit, with the span in a tooltip.
    Repeater {
        model: strip.count
        Item {
            id: caption
            required property int index
            readonly property var column: strip.columnAt(index)
            readonly property bool roomy: full.implicitWidth + 8 <= width
            objectName: "bandCaption_" + index
            x: strip.xOf(column.loFraction)
            width: strip.xOf(column.hiFraction) - x
            height: 16
            TextMetrics {
                id: full
                font: name.font
                text: caption.column.name + " " + caption.column.span
            }
            Text {
                id: name
                objectName: "bandCaptionText_" + caption.index
                anchors { left: parent.left; right: parent.right; leftMargin: 4; verticalCenter: parent.verticalCenter }
                elide: Text.ElideRight
                text: caption.roomy ? full.text : caption.column.name
                color: strip.colourOf(caption.column)
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold; letterSpacing: 0.5 }
            }
            MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
            Tip { text: caption.column.name + " " + caption.column.span; shown: hover.containsMouse && !caption.roomy }
        }
    }

    // Axis labels, left out where a handle's value covers them.
    Repeater {
        model: [{ hz: 100, text: "100" }, { hz: 1000, text: "1k" }, { hz: 10000, text: "10k" }]
        Text {
            required property var modelData
            readonly property real at: strip.width * Math.log(modelData.hz / 20) / Math.log(1000)
            function covered() {
                for (const c of strip.bands.crossovers || [])
                    if (Math.abs(strip.xOf(c.fraction) - at) < 40) return true
                return false
            }
            visible: strip.count > 0 && !covered()
            x: at - width / 2
            y: Theme.bandStripHeight - 16 + (16 - height) / 2
            text: modelData.text
            color: Theme.graphAxisText
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }

    Item {
        id: handles
        width: strip.width
        height: strip.height
        Repeater {
            model: strip.crossings
            BandHandle {
                required property int index
                inserts: strip.inserts
                crossIndex: index
                crossover: strip.crossoverAt(index)
                plotWidth: strip.width
                stripWidth: strip.width
                pillUp: strip.pillUp(index)
            }
        }
    }
}
