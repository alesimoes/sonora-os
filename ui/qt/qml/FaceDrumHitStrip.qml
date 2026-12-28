// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger's hit strip: the last six seconds of hits, one bar each,
// its height the hit's level, and the threshold as a line that is dragged.
// What happened to a hit is said by shape as well as colour: a solid bar
// triggered, a hollow one was under the threshold, a cross is leakage, an
// exclamation came too soon. The bars come from the hit_* meters: a move of
// hit_count is a new hit.
//
// It also proposes what "Set from track" takes (`proposal`), from the hits
// it has seen. The history is this insert's: it is dropped when the panel
// turns to another.
import QtQuick
import Sonora

Rectangle {
    id: strip
    required property FaceBridge face
    // Where Set from track would put the two, drawn as ghosts; null: none.
    property var ghost: null
    readonly property int spanMs: 6000
    readonly property int scaleW: 28
    readonly property real plotW: width - scaleW - 6
    readonly property real plotH: height - 26

    // [{level, kind, at}], oldest first; `at` is when the frame arrived.
    property var hits: []
    property real now: 0
    // The last hit_count read; -1: no frame yet.
    property real seen: -1
    property int total: 0
    property int ignored: 0
    // The levels of the hits of this insert that were a drum (triggered or
    // too quiet), and how many triggered: what the two buttons work from.
    property var levels: []
    property int triggered: 0
    readonly property var names: ({ 1: "triggered", 2: "under the threshold", 3: "leakage", 4: "too soon" })
    signal hit()

    objectName: "drumHitStrip"
    color: "#0f1213"
    radius: 3
    border.color: "#050606"

    function yFor(db) { return 6 + Math.max(0, Math.min(60, -db)) / 60 * plotH }
    function xFor(at) { return scaleW + plotW * (1 - (now - at) / spanMs) }

    function clear() {
        hits = []; levels = []; seen = -1
        total = 0; ignored = 0; triggered = 0
        ghost = null
    }
    function meterNow(id) {
        const v = face.meterValues[id]
        return v !== undefined && v.valid === true ? v.value : undefined
    }
    function read() {
        const count = meterNow("hit_count")
        if (count === undefined) return
        const before = seen
        seen = count
        // The first frame, or an engine that started counting again: nothing
        // to draw, the last hit happened at an unknown time.
        // The count wraps; zero is a reset, not a hit.
        if (before < 0 || count === before || count === 0) return
        const kind = Math.round(meterNow("hit_kind") ?? 0)
        const level = meterNow("hit_level")
        if (kind < 1 || kind > 4 || level === undefined) return
        now = Date.now()
        const kept = hits.filter(h => now - h.at < spanMs)
        kept.push({ level: level, kind: kind, at: now })
        hits = kept
        total += 1
        if (kind !== 1) ignored += 1
        if (kind === 1) { triggered += 1; hit() }
        if (kind === 1 || kind === 2) levels = levels.concat([level]).slice(-64)
    }
    // {threshold, reference} in dBFS, or null before eight hits: the
    // threshold halfway between the loud group and the quiet one (the widest
    // gap, if it is a real one), else 6 dB under the softest hit; the
    // reference near the top of the loud group.
    function proposal() {
        if (levels.length < 8) return null
        const sorted = levels.slice().sort((a, b) => a - b)
        let gap = 0, at = 0
        for (let i = 1; i < sorted.length; ++i)
            if (sorted[i] - sorted[i - 1] > gap) { gap = sorted[i] - sorted[i - 1]; at = i }
        const split = gap >= 6
        const loud = split ? sorted.slice(at) : sorted
        const threshold = split ? (sorted[at] + sorted[at - 1]) / 2 : sorted[0] - 6
        const reference = loud[Math.round(0.9 * (loud.length - 1))]
        return { threshold: Math.max(-60, Math.min(0, Math.round(threshold))),
                 reference: Math.max(-40, Math.min(0, Math.round(reference))) }
    }

    Connections {
        target: strip.face.inserts
        function onTelemetryChanged() { strip.read() }
        function onPanelInsertChanged() { strip.clear() }
    }
    Component.onCompleted: read()
    // The bars scroll ten times a second, only while there are any.
    Timer {
        interval: 100
        repeat: true
        running: strip.visible && strip.hits.length > 0
        onTriggered: {
            strip.now = Date.now()
            if (strip.now - strip.hits[0].at >= strip.spanMs)
                strip.hits = strip.hits.filter(h => strip.now - h.at < strip.spanMs)
        }
    }

    Repeater {
        model: [0, -24, -60]
        Text {
            required property int modelData
            x: strip.scaleW - width - 4; y: strip.yFor(modelData) - height / 2
            text: modelData
            color: "#8d9598"
            font { family: Theme.fontFamily; pixelSize: 8 }
        }
    }

    Repeater {
        model: strip.hits.length
        Item {
            id: mark
            required property int index
            readonly property var one: strip.hits[index]
            objectName: "drumHit_" + index
            visible: one !== undefined && x >= strip.scaleW
            x: one !== undefined ? strip.xFor(one.at) - width : 0
            y: one !== undefined ? strip.yFor(one.level) : 0
            width: 7
            height: Math.max(2, 6 + strip.plotH - y)
            Rectangle {
                visible: mark.one !== undefined && mark.one.kind <= 2
                anchors.fill: parent
                color: mark.one !== undefined && mark.one.kind === 1 ? "#5be37a" : "transparent"
                border.color: mark.one !== undefined && mark.one.kind === 1 ? "#5be37a" : "#9aa3a6"
            }
            Text {
                visible: mark.one !== undefined && mark.one.kind > 2
                anchors.horizontalCenter: parent.horizontalCenter
                y: -height / 2
                text: mark.one !== undefined && mark.one.kind === 3 ? "\u2715" : "!"
                color: mark.one !== undefined && mark.one.kind === 3 ? "#f0c24a" : "#e8776b"
                font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold }
            }
            Rectangle {
                visible: mark.one !== undefined && mark.one.kind > 2
                anchors.horizontalCenter: parent.horizontalCenter
                width: 1; height: parent.height
                color: "#6a7173"
            }
        }
    }

    // The threshold, dragged anywhere in the plot.
    Rectangle {
        objectName: "drumThresholdLine"
        x: strip.scaleW
        y: strip.yFor(-60 + 60 * strip.face.now("threshold").position)
        width: strip.plotW; height: 1
        color: "#e6e9ea"
    }
    Rectangle {
        objectName: "drumGhostThreshold"
        visible: strip.ghost !== null
        x: strip.scaleW; y: strip.ghost !== null ? strip.yFor(strip.ghost.threshold) : 0
        width: strip.plotW; height: 1
        color: "#6fb7ff"
    }
    Rectangle {
        objectName: "drumGhostReference"
        visible: strip.ghost !== null
        x: strip.scaleW; y: strip.ghost !== null ? strip.yFor(strip.ghost.reference) : 0
        width: strip.plotW; height: 1
        color: "#c59bff"
    }
    Text {
        visible: strip.ghost !== null
        anchors { right: parent.right; rightMargin: 6; top: parent.top; topMargin: 2 }
        text: strip.ghost !== null ? "threshold " + strip.ghost.threshold + " dB, ref " + strip.ghost.reference + " dB" : ""
        color: "#6fb7ff"
        font { family: Theme.fontFamily; pixelSize: 9 }
    }

    Text {
        objectName: "drumStripEmpty"
        visible: strip.hits.length === 0
        anchors.centerIn: parent
        text: "Play the track to see its hits."
        color: "#8d9598"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }

    MouseArea {
        id: area
        objectName: "drumStripArea"
        anchors { fill: parent; bottomMargin: 18; leftMargin: strip.scaleW }
        preventStealing: true
        hoverEnabled: true
        property string over: ""
        function set(my) {
            const db = -60 * Math.max(0, Math.min(1, (my - 6) / strip.plotH))
            strip.face.move("threshold", (db + 60) / 60)
        }
        function describe(mx) {
            const px = mx + strip.scaleW
            for (let i = strip.hits.length - 1; i >= 0; --i) {
                const h = strip.hits[i], right = strip.xFor(h.at)
                if (px <= right + 1 && px >= right - 8)
                    return h.level.toFixed(1) + " dB, " + strip.names[h.kind] + ", "
                           + (Math.max(0, strip.now - h.at) / 1000).toFixed(1) + " s ago"
            }
            return ""
        }
        onPressed: (m) => {
            if (m.modifiers & Qt.AltModifier) { strip.face.reset("threshold"); return }
            strip.face.begin()
            set(m.y)
        }
        onPositionChanged: (m) => {
            if (!pressed) over = describe(m.x)
            else if (!(m.modifiers & Qt.AltModifier)) set(m.y)
        }
        onReleased: (m) => { if (!(m.modifiers & Qt.AltModifier)) strip.face.end() }
    }
    Tip {
        scale: 1 / strip.face.drawScale
        transformOrigin: Item.Top
        text: area.over !== "" ? area.over : strip.face.help("threshold")
        shown: area.containsMouse && !area.pressed
        delay: 300
    }

    Text {
        x: strip.scaleW; anchors { bottom: parent.bottom; bottomMargin: 4 }
        text: "last 6 s    \u25ae triggered  \u25af quiet  \u2715 leakage  ! too soon"
        color: "#8d9598"
        font { family: Theme.fontFamily; pixelSize: 9 }
    }
    Text {
        objectName: "drumStripCount"
        anchors { right: parent.right; rightMargin: 6; bottom: parent.bottom; bottomMargin: 4 }
        text: strip.total + " hits, " + strip.ignored + " ignored"
        color: "#8d9598"
        font { family: Theme.fontFamily; pixelSize: 9 }
    }
}
