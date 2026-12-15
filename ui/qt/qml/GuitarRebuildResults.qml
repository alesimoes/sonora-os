// SPDX-License-Identifier: GPL-3.0-or-later
//
// The result of the Guitar Rebuild window (docs/design/guitar-rebuild.md 2.4 to
// 2.8): a plain spectrum view (reference, yours, what remains), the six
// meters, the two index rows, the corrective EQ, the layer cards, the summary
// and the notes. Every value is the proposal's as received; nothing is
// recomputed here. A stale result is greyed, not hidden.
import QtQuick
import Sonora

Column {
    id: res
    required property var gr
    readonly property var v: gr.view
    readonly property var lb: gr.labels
    readonly property color ink: v.greyed ? Theme.textSecondary : Theme.text
    spacing: Theme.space2
    objectName: "guitarRebuildResults"

    // --- the verdict: within or outside the tolerance; Apply is never disabled by it ---
    Rectangle {
        objectName: "guitarVerdict"
        width: parent.width
        height: verdictText.implicitHeight + 2 * Theme.space2
        radius: Theme.radiusSmall
        color: Theme.raised
        border.color: res.v.withinTolerance ? Theme.toneWithin : Theme.caution
        Text {
            id: verdictText
            anchors { fill: parent; margins: Theme.space2 }
            wrapMode: Text.Wrap
            text: res.v.toleranceVerdict + "   " + res.v.iterationsText
            color: res.ink
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
    }
    Text {
        visible: res.v.applyNote.length > 0
        objectName: "guitarApplyNote"
        width: parent.width
        wrapMode: Text.Wrap
        text: res.v.applyNote
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    // --- the band curve: one line per series over the point list ---
    Text {
        text: res.lb.curve
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Rectangle {
        id: plot
        objectName: "guitarCurve"
        width: parent.width
        height: 200
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.borderSubtle
        Accessible.role: Accessible.List
        Accessible.name: res.v.curveRows.join("; ")
        readonly property var pts: res.v.curve
        onPtsChanged: canvas.requestPaint()
        Canvas {
            id: canvas
            anchors.fill: parent
            onWidthChanged: requestPaint()
            function px(hz) {  // log axis, 80 Hz to 9 kHz
                return 20 + (Math.log(hz / 80) / Math.log(9000 / 80)) * (width - 40)
            }
            function py(db) { return height / 2 - Math.max(-12, Math.min(12, db)) / 12 * (height / 2 - 12) }
            function line(c, pts, key, colour, dash) {
                c.strokeStyle = colour
                c.lineWidth = 2
                c.setLineDash(dash)
                c.beginPath()
                for (let i = 0; i < pts.length; ++i) {
                    if (i === 0) c.moveTo(px(pts[i].hz), py(pts[i][key]))
                    else c.lineTo(px(pts[i].hz), py(pts[i][key]))
                }
                c.stroke()
            }
            onPaint: {
                const c = getContext("2d")
                c.reset()
                const pts = plot.pts
                c.strokeStyle = Theme.borderSubtle
                c.lineWidth = 1
                for (let g = -12; g <= 12; g += 6) {
                    c.beginPath(); c.moveTo(0, py(g)); c.lineTo(width, py(g)); c.stroke()
                }
                if (!pts || pts.length === 0) return
                line(c, pts, "nowDb", Theme.text, [])
                line(c, pts, "targetDb", Theme.accent, [6, 4])
                line(c, pts, "remainingDb", Theme.toneWithin, [2, 3])
            }
        }
        Text {
            anchors { right: parent.right; top: parent.top; margins: Theme.space1 }
            text: res.lb.legendNow + " / " + res.lb.legendTarget + " / " + res.lb.legendRemaining
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }

    // --- six meters, then mud and harsh ---
    Text {
        text: res.lb.meters
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Repeater {
        model: res.v.meters
        Item {
            id: row
            required property var modelData
            width: res.width
            height: 40
            Accessible.role: Accessible.StaticText
            Accessible.name: modelData.accessible
            objectName: "guitarMeter_" + modelData.name
            Column {
                width: 112
                Text { text: row.modelData.name; color: res.ink
                       font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                Text { text: row.modelData.range; color: Theme.textSecondary
                       font { family: Theme.fontFamily; pixelSize: Theme.textSmall } }
            }
            Rectangle {  // axis -6 to +6 around the target; the tick is the target
                id: bar
                x: 120
                width: Math.max(240, parent.width - 120 - 232 - 72 - 2 * Theme.space2)
                anchors.verticalCenter: parent.verticalCenter
                height: 10
                color: Theme.sunken
                border.color: Theme.borderSubtle
                function at(db) { return (Math.max(-6, Math.min(6, db)) + 6) / 12 * (width - 8) }
                Rectangle { x: bar.at(-1.5); width: bar.at(1.5) - bar.at(-1.5); height: parent.height; color: Theme.raised }
                Rectangle { x: bar.at(0) + 3.5; width: 1; height: parent.height; color: Theme.text }
                Rectangle {  // now
                    x: bar.at(row.modelData.nowDb - row.modelData.targetDb)
                    y: 1; width: 8; height: 8; radius: 4; color: "transparent"; border.color: Theme.text
                }
                Rectangle {  // after
                    x: bar.at(row.modelData.afterDb - row.modelData.targetDb)
                    y: 1; width: 8; height: 8; radius: 4
                    color: row.modelData.tone === "beyond" ? Theme.toneBeyond : Theme.toneWithin
                }
            }
            Text {
                anchors { left: bar.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                width: 232
                text: row.modelData.now + "   " + row.modelData.target + "   " + row.modelData.after + " dB"
                color: res.ink
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
            MixBalanceChip {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 72
                tone: row.modelData.tone
                label: row.modelData.word
            }
        }
    }
    Repeater {
        model: [res.v.mud, res.v.harsh]
        Item {
            required property var modelData
            width: res.width
            height: 24
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.name + "  " + modelData.value + "  (" + modelData.limit + ")"
                color: res.ink
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
            MixBalanceChip {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 72
                tone: modelData.tone
                label: modelData.word
            }
        }
    }

    // --- corrective EQ ---
    Text {
        text: res.v.eqTitle
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Text {
        visible: res.v.eqRows.length === 0
        text: res.v.eqEmpty
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Repeater {
        model: res.v.eqRows
        Text {
            required property string modelData
            text: modelData
            color: res.ink
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
    }

    // --- layers ---
    Text {
        text: res.v.layersTitle
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Text {
        visible: res.v.layers.length === 0
        text: res.v.layersEmpty
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Flickable {
        width: parent.width
        height: res.v.layers.length > 0 ? 152 : 0
        contentWidth: cards.width
        clip: true
        Row {
            id: cards
            spacing: Theme.space2
            Repeater {
                model: res.v.layers
                Rectangle {
                    id: card
                    required property var modelData
                    width: 176; height: 152
                    radius: Theme.radiusSmall
                    color: Theme.raised
                    border.color: activeFocus ? Theme.accent : Theme.borderSubtle
                    activeFocusOnTab: true
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.accessible
                    Keys.onLeftPressed: { const p = nextItemInFocusChain(false); if (p) p.forceActiveFocus() }
                    Keys.onRightPressed: { const n = nextItemInFocusChain(true); if (n) n.forceActiveFocus() }
                    Column {
                        x: Theme.space2; y: Theme.space1
                        width: parent.width - 2 * Theme.space2
                        Text { text: card.modelData.name; color: res.ink; width: parent.width; elide: Text.ElideRight; height: 20
                               font { family: Theme.fontFamily; pixelSize: Theme.textBody } }
                        Repeater {
                            model: [card.modelData.band, card.modelData.notch, card.modelData.drive,
                                    card.modelData.send, card.modelData.width]
                            Text { required property string modelData; text: modelData; width: parent.width; height: 16
                                   elide: Text.ElideRight; color: Theme.textSecondary
                                   font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } } }
                        }
                    }
                }
            }
        }
    }

    // --- summary and notes ---
    Row {
        spacing: Theme.space2
        Text {
            objectName: "guitarSummary"
            text: res.v.summary
            color: (res.v.loudnessOver || res.v.correlationUnder) ? Theme.caution : res.ink
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Text {
            visible: res.v.loudnessOver || res.v.correlationUnder
            text: res.lb.over
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
        }
    }
    Text {
        visible: res.v.notes.length > 0
        text: res.lb.notes
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Repeater {
        model: res.v.notes
        Text {
            required property string modelData
            width: res.width
            text: modelData
            elide: Text.ElideRight
            color: res.ink
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Text {
        visible: res.v.approximate.length > 0
        text: res.v.approximate
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
