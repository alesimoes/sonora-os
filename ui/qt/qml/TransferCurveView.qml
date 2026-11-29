// SPDX-License-Identifier: GPL-3.0-or-later
//
// A dynamics plugin's static transfer curve (docs/design/response-graphs.md
// section 4): input dB against output dB over -60..0, the live level as a
// dot on it, and the threshold as the one thing that can be dragged. The
// knee, ratio and the rest stay knobs.
//
// The dot is drawn from the meters as they come, without animation, so it
// does not lag the meter beside it. With no level it is not drawn: a dot
// parked at the corner would read as silence.
import QtQuick
import Sonora

Item {
    id: view
    property var curve: []              // 128 output dB over -60..0 input dB
    property bool hasLevel: false
    property real inDb: -60
    property real outDb: -60
    property bool thresholdAvailable: false
    property real threshold: -20
    property real thresholdMin: -60
    property real thresholdMax: 0
    property bool kneeAvailable: false
    property real knee: 0
    property bool live: true
    property string emptyText: "waiting for the plugin"
    signal thresholdMoved(real db, bool fine)
    signal thresholdReleased()

    readonly property real lo: -60
    readonly property real hi: 0
    readonly property real plotX: 26
    readonly property real plotY: 6
    readonly property real plotW: width - 32
    readonly property real plotH: height - 20
    property bool dragging: false
    property real dragDb: 0
    readonly property real shownThreshold: dragging ? dragDb : threshold
    implicitWidth: 212
    implicitHeight: 200

    function xOf(db) { return plotX + plotW * (Math.max(lo, Math.min(hi, db)) - lo) / (hi - lo) }
    function yOf(db) { return plotY + plotH * (1 - (Math.max(lo, Math.min(hi, db)) - lo) / (hi - lo)) }
    function a(c, alpha) { return Qt.rgba(c.r, c.g, c.b, alpha) }

    onCurveChanged: lines.requestPaint()
    onKneeChanged: lines.requestPaint()
    onShownThresholdChanged: lines.requestPaint()
    onLiveChanged: lines.requestPaint()
    onWidthChanged: { frame.requestPaint(); lines.requestPaint() }
    onHeightChanged: { frame.requestPaint(); lines.requestPaint() }

    Accessible.role: Accessible.Graphic
    Accessible.name: "Transfer curve"

    Canvas {
        id: frame
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = Theme.graphWell
            ctx.fillRect(view.plotX, view.plotY, view.plotW, view.plotH)
            ctx.font = "9px " + Theme.fontFamily + ", sans-serif"
            ctx.lineWidth = 1
            for (let db = -60; db <= 0; db += 12) {
                const x = Math.round(view.xOf(db)) + 0.5, y = Math.round(view.yOf(db)) + 0.5
                ctx.strokeStyle = Theme.graphGridMajor
                ctx.beginPath(); ctx.moveTo(x, view.plotY); ctx.lineTo(x, view.plotY + view.plotH); ctx.stroke()
                ctx.beginPath(); ctx.moveTo(view.plotX, y); ctx.lineTo(view.plotX + view.plotW, y); ctx.stroke()
                ctx.fillStyle = Theme.graphAxisText
                ctx.textAlign = "right"
                ctx.fillText("" + db, view.plotX - 4, y + 3)
                ctx.textAlign = "center"
                // The corner's -60 would sit on the y axis's: nudge it in.
                ctx.fillText("" + db, db === -60 ? x + 10 : Math.min(x, view.width - 8), view.plotY + view.plotH + 11)
            }
            ctx.strokeStyle = Theme.graphBorder
            ctx.strokeRect(view.plotX + 0.5, view.plotY + 0.5, view.plotW - 1, view.plotH - 1)
        }
    }

    Canvas {
        id: lines
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const pts = view.curve
            if (!pts || pts.length < 2) return
            const n = pts.length
            const inAt = (i) => view.lo + (view.hi - view.lo) * i / (n - 1)
            if (view.kneeAvailable && view.knee > 0 && view.thresholdAvailable) {
                const x0 = view.xOf(view.shownThreshold - view.knee / 2), x1 = view.xOf(view.shownThreshold + view.knee / 2)
                ctx.fillStyle = view.a(Theme.graphThreshold, 0.08)
                ctx.fillRect(x0, view.plotY, x1 - x0, view.plotH)
            }
            // Unity diagonal, dotted.
            ctx.lineWidth = 1.5
            ctx.setLineDash([1, 3]); ctx.strokeStyle = Theme.graphZero
            ctx.beginPath(); ctx.moveTo(view.xOf(view.lo), view.yOf(view.lo)); ctx.lineTo(view.xOf(view.hi), view.yOf(view.hi)); ctx.stroke()
            ctx.setLineDash([])
            // Gain reduction: between the diagonal and the curve. Under it the
            // plugin takes level off; above it (an upward processor) it adds.
            let below = 0
            for (let i = 0; i < n; ++i) below += pts[i] - inAt(i)
            ctx.beginPath()
            for (let i = 0; i < n; ++i) {
                if (i === 0) ctx.moveTo(view.xOf(inAt(i)), view.yOf(pts[i])); else ctx.lineTo(view.xOf(inAt(i)), view.yOf(pts[i]))
            }
            for (let i = n - 1; i >= 0; --i) ctx.lineTo(view.xOf(inAt(i)), view.yOf(inAt(i)))
            ctx.closePath()
            ctx.fillStyle = view.a(below <= 0 ? Theme.graphThreshold : Theme.graphLevel, 0.16)
            ctx.fill()
            ctx.lineWidth = 2; ctx.lineJoin = "round"
            ctx.strokeStyle = view.live ? Theme.graphCurveSum : view.a(Theme.graphStale, 0.8)
            ctx.beginPath()
            for (let i = 0; i < n; ++i) {
                if (i === 0) ctx.moveTo(view.xOf(inAt(i)), view.yOf(pts[i])); else ctx.lineTo(view.xOf(inAt(i)), view.yOf(pts[i]))
            }
            ctx.stroke()
        }
    }

    // The live level, from the meters: clamps to the plot, hides its feed
    // lines at the lower-left corner, never animates.
    Canvas {
        id: dot
        anchors.fill: parent
        visible: view.hasLevel && view.curve.length > 1
        renderTarget: Canvas.Image
        property real dx: view.xOf(view.inDb)
        property real dy: view.yOf(view.outDb)
        onDxChanged: requestPaint()
        onDyChanged: requestPaint()
        onVisibleChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const corner = view.inDb <= view.lo && view.outDb <= view.lo
            if (!corner) {
                ctx.lineWidth = 1; ctx.setLineDash([2, 2]); ctx.strokeStyle = view.a(Theme.graphLevel, 0.8)
                ctx.beginPath(); ctx.moveTo(dx, dy); ctx.lineTo(dx, view.plotY + view.plotH)
                ctx.moveTo(dx, dy); ctx.lineTo(view.plotX, dy); ctx.stroke()
                ctx.setLineDash([])
            }
            ctx.beginPath(); ctx.arc(dx, dy, 5, 0, 2 * Math.PI)
            ctx.fillStyle = Theme.graphLevel; ctx.fill()
            ctx.lineWidth = 1.5; ctx.strokeStyle = Theme.graphText; ctx.stroke()
        }
    }

    // The threshold: a dashed line and a handle that is the only draggable
    // thing here. 24 px wide strip over the line, snapping to 0.5 dB.
    Item {
        id: handle
        visible: view.thresholdAvailable && view.curve.length > 1
        x: view.xOf(view.shownThreshold) - 12
        y: view.plotY
        width: 24
        height: view.plotH
        Canvas {
            anchors.fill: parent
            property real marker: view.shownThreshold
            onMarkerChanged: requestPaint()
            onHeightChanged: requestPaint()
            // A canvas hidden when it was made never painted: without this the
            // handle stays an unpainted block over the curve once the data comes.
            onVisibleChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.lineWidth = 1.5; ctx.setLineDash([4, 3]); ctx.strokeStyle = Theme.graphThreshold
                ctx.beginPath(); ctx.moveTo(12, 0); ctx.lineTo(12, height - 10); ctx.stroke()
                ctx.setLineDash([])
                ctx.beginPath(); ctx.moveTo(12, height - 10); ctx.lineTo(18, height); ctx.lineTo(6, height); ctx.closePath()
                ctx.fillStyle = Theme.graphThreshold; ctx.fill()
                ctx.lineWidth = 1; ctx.strokeStyle = Theme.window; ctx.stroke()
            }
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.SizeHorCursor
            function dbAtPointer(m) {
                const p = mapToItem(view, m.x, m.y)
                return view.lo + (p.x - view.plotX) / view.plotW * (view.hi - view.lo)
            }
            onPressed: (m) => { view.dragging = true; view.dragDb = view.threshold }
            onPositionChanged: (m) => {
                if (!view.dragging) return
                const fine = (m.modifiers & Qt.ShiftModifier) !== 0
                const raw = Math.max(view.thresholdMin, Math.min(view.thresholdMax, dbAtPointer(m)))
                view.dragDb = fine ? Math.round(raw * 10) / 10 : Math.round(raw * 2) / 2
                view.thresholdMoved(raw, fine)
            }
            onReleased: { view.dragging = false; view.thresholdReleased() }
            onCanceled: { view.dragging = false; view.thresholdReleased() }
        }
        Accessible.role: Accessible.Slider
        Accessible.name: "Threshold"
        Accessible.description: view.shownThreshold.toFixed(1) + " dB"
        activeFocusOnTab: true
        Rectangle {
            anchors.fill: parent
            visible: parent.activeFocus
            color: "transparent"
            border { width: 2; color: Theme.accent }
        }
        Keys.onPressed: (e) => {
            const step = (e.modifiers & Qt.ShiftModifier) ? 0.1 : 0.5
            if (e.key === Qt.Key_Left || e.key === Qt.Key_Down) view.thresholdMoved(view.threshold - step, step < 0.5)
            else if (e.key === Qt.Key_Right || e.key === Qt.Key_Up) view.thresholdMoved(view.threshold + step, step < 0.5)
            else return
            view.thresholdReleased()
            e.accepted = true
        }
    }

    Rectangle {
        visible: !view.curve || view.curve.length < 2
        anchors.centerIn: parent
        width: msg.implicitWidth + 16; height: 20; radius: Theme.radiusSmall
        color: Theme.window
        border.color: Theme.graphBorder
        Text {
            id: msg
            anchors.centerIn: parent
            text: view.emptyText
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
