// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer's note lane (docs/design/guitar-layer.md §2): one row per
// semitone, a note as a bar on its root's row with its chord voices thinner
// on theirs, opacity by confidence, palm mutes hatched, muted notes as an
// outline, the selection in amber. Click selects (Shift adds); dragging a
// bar's edge moves its start or end, sent on release. Ctrl+wheel zooms.
import QtQuick
import Sonora

Rectangle {
    id: lane
    required property var controller
    readonly property var gl: controller
    readonly property var v: gl.view
    readonly property int rowH: 14
    readonly property int low: v.lowSemitone
    readonly property int high: v.highSemitone
    readonly property color amber: "#E0A040"
    property real pxPerS: 120
    readonly property var names: ["A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#"]

    function noteName(s) {
        const i = ((s % 12) + 12) % 12
        return names[i] + (4 + Math.floor((s + 9) / 12))
    }
    function yOf(s) { return (high - s) * rowH }

    color: Theme.sunken
    radius: Theme.radiusSmall
    clip: true

    Column {   // the pitch axis
        id: axis
        width: 40
        y: -flick.contentY
        Repeater {
            model: lane.high - lane.low + 1
            Text {
                required property int index
                readonly property int semi: lane.high - index
                width: axis.width
                height: lane.rowH
                text: lane.noteName(semi)
                horizontalAlignment: Text.AlignRight
                color: ((semi % 12) + 12) % 12 === 3 ? Theme.text : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
            }
        }
    }

    Flickable {
        id: flick
        anchors { left: axis.right; leftMargin: Theme.space1; right: parent.right; top: parent.top; bottom: parent.bottom }
        contentWidth: Math.max(width, lane.v.lengthS * lane.pxPerS)
        contentHeight: (lane.high - lane.low + 1) * lane.rowH
        clip: true

        MouseArea {
            anchors.fill: parent
            onClicked: lane.gl.clearSelection()
            // Only a controller that takes new notes (AS Root's note map).
            onDoubleClicked: (m) => {
                if (lane.gl.addNote !== undefined)
                    lane.gl.addNote(m.x / lane.pxPerS, lane.high - Math.floor(m.y / lane.rowH))
            }
            onWheel: (w) => {
                if (!(w.modifiers & Qt.ControlModifier)) { w.accepted = false; return }
                lane.pxPerS = Math.max(20, Math.min(2000, lane.pxPerS * (w.angleDelta.y > 0 ? 1.25 : 0.8)))
            }
        }

        Repeater {   // C rows ruled
            model: lane.high - lane.low + 1
            Rectangle {
                required property int index
                y: index * lane.rowH
                width: flick.contentWidth
                height: 1
                visible: (((lane.high - index) % 12) + 12) % 12 === 3
                color: Theme.borderSubtle
            }
        }

        Repeater {
            model: lane.gl.notes
            Item {
                id: note
                required property var modelData
                required property int index
                readonly property var n: modelData
                property real dragStart: n.startS
                property real dragEnd: n.endS
                x: dragStart * lane.pxPerS
                width: Math.max(3, (dragEnd - dragStart) * lane.pxPerS)
                height: flick.contentHeight
                opacity: 0.35 + 0.65 * n.confidence

                Repeater {   // chord voices past the root
                    model: note.n.voices.length > 1 ? note.n.voices.slice(1) : []
                    Rectangle {
                        required property var modelData
                        y: lane.yOf(modelData) + lane.rowH * 0.2
                        width: note.width
                        height: lane.rowH * 0.6
                        radius: 2
                        color: note.n.muted ? "transparent" : Theme.accent
                        border.color: note.n.muted ? Theme.textSecondary : Theme.accent
                    }
                }
                Rectangle {
                    id: bar
                    y: lane.yOf(note.n.semitone)
                    width: note.width
                    height: lane.rowH
                    radius: 3
                    color: note.n.muted ? "transparent" : Theme.accent
                    border.width: note.n.selected ? 2 : 1
                    border.color: note.n.selected ? lane.amber : (note.n.muted ? Theme.textSecondary : Theme.accent)
                    Canvas {   // palm mute: a 45 degree hatch, 6 px apart
                        anchors.fill: parent
                        visible: note.n.palm
                        onWidthChanged: requestPaint()
                        onPaint: {
                            const c = getContext("2d")
                            c.reset()
                            c.strokeStyle = Theme.panel
                            c.lineWidth = 1
                            for (let x = -height; x < width; x += 6) {
                                c.beginPath()
                                c.moveTo(x, height)
                                c.lineTo(x + height, 0)
                                c.stroke()
                            }
                        }
                    }
                    MouseArea {
                        anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
                        onClicked: (m) => lane.gl.select(note.index, (m.modifiers & Qt.ShiftModifier) !== 0)
                    }
                    MouseArea {   // the start edge
                        width: 6
                        height: parent.height
                        cursorShape: Qt.SizeHorCursor
                        property real from: 0
                        onPressed: (m) => from = m.x
                        onPositionChanged: (m) => note.dragStart = Math.min(note.dragEnd - 0.01,
                                                   Math.max(0, note.dragStart + (m.x - from) / lane.pxPerS))
                        onReleased: lane.gl.setSpan(note.index, note.dragStart, note.dragEnd)
                    }
                    MouseArea {   // the end edge
                        anchors.right: parent.right
                        width: 6
                        height: parent.height
                        cursorShape: Qt.SizeHorCursor
                        property real from: 0
                        onPressed: (m) => from = m.x
                        onPositionChanged: (m) => note.dragEnd = Math.max(note.dragStart + 0.01,
                                                 note.dragEnd + (m.x - from) / lane.pxPerS)
                        onReleased: lane.gl.setSpan(note.index, note.dragStart, note.dragEnd)
                    }
                }
            }
        }
    }
}
