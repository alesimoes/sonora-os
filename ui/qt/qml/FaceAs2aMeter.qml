// SPDX-License-Identifier: GPL-3.0-or-later
//
// The backlit VU meter of the AS-2A faceplate: a recessed bezel 162 x 104
// round a 150 x 92 warm scale, a needle that pivots below the window, and a
// pane of glass over it that does not move. The needle follows two one-pole
// smoothers in series (critically damped, 300 ms to 99 % of a step), run on
// the interface thread from the meter value; nothing here is DSP and nothing
// touches the audio thread.
//
// GR mode: the needle rests at 0 (the right end of the black scale) and
// moves left as the reduction grows, 0 to -20 dB. OUT mode: the output level
// in VU, 0 VU at -18 dBFS. With no frame from the plug-in the needle lies on
// its left stop and the dial says NO DATA: a needle resting at 0 would read
// as "no reduction" (a control that lies). Bypassed: the needle rests where
// its mode rests and the face dims.
import QtQuick
import Sonora

Item {
    id: m
    property bool valid: false
    property bool bypassed: false
    // 0 gain reduction, 1 output level.
    property int mode: 0
    property real grDb: 0
    property real outDbfs: -60
    // The pilot lamp's 0..1, the backlight breathes with it.
    property real lamp: 0.8
    property color scaleInk: "#3a1f0c"
    property color red: "#b3260f"

    // The printed scale is not linear in VU: the arc fraction of each mark.
    readonly property var marks: [[-20, 0.0], [-10, 0.2], [-7, 0.33], [-5, 0.45], [-3, 0.58], [0, 0.76],
                                  [1, 0.84], [2, 0.92], [3, 1.0]]
    readonly property real half: 40
    function fractionOf(v) {
        const s = marks
        if (v <= s[0][0]) return 0
        for (let i = 1; i < s.length; ++i)
            if (v <= s[i][0]) return s[i - 1][1] + (s[i][1] - s[i - 1][1]) * (v - s[i - 1][0]) / (s[i][0] - s[i - 1][0])
        return 1
    }
    function degOf(fraction) { return -half + 2 * half * fraction }

    readonly property real restVu: mode === 0 ? 0 : -20
    // Where the needle is going, in VU.
    readonly property real targetVu: !valid ? -20 : bypassed ? restVu
                                     : mode === 0 ? -Math.min(20, Math.max(0, grDb))
                                                  : Math.max(-20, Math.min(3, outDbfs + 18))
    readonly property real targetDeg: degOf(fractionOf(targetVu))
    // Where it is: two smoothers in series.
    property real stage1: -20
    property real stage2: -20
    readonly property real needleDeg: degOf(fractionOf(stage2))
    readonly property real tau: 45.2
    readonly property bool moving: Math.abs(targetVu - stage2) > 0.005 || Math.abs(stage1 - stage2) > 0.005
    function advance(ms) {
        const a = 1 - Math.exp(-ms / tau)
        stage1 += (targetVu - stage1) * a
        stage2 += (stage1 - stage2) * a
    }
    function settle() { stage1 = targetVu; stage2 = targetVu }
    Component.onCompleted: settle()

    readonly property string readout: !valid ? "NO DATA" : mode === 0 ? "-" + Math.min(20, Math.max(0, grDb)).toFixed(1) + " dB"
                                                                     : Math.max(-20, outDbfs + 18).toFixed(1) + " VU"
    objectName: "as2aMeter"
    width: 162
    height: 104
    Accessible.role: Accessible.ProgressBar
    Accessible.name: mode === 0 ? "Gain reduction" : "Output level"
    Accessible.description: readout

    FrameAnimation {
        running: m.visible && m.moving
        onTriggered: m.advance(frameTime * 1000)
    }

    // The recessed bezel: dark at the top inner edge, lit at the bottom.
    Rectangle {
        anchors.fill: parent
        radius: 4
        border.color: "#70000000"
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#8c8f93" }
            GradientStop { position: 1.0; color: "#d4d6d8" }
        }
    }

    Item {
        id: win
        objectName: "as2aMeterFace"
        x: 6; y: 6; width: 150; height: 92
        clip: true
        // No signal or bypassed: the face dims.
        opacity: m.valid && !m.bypassed ? 1 : 0.6

        // The warm light, brightest low in the middle, breathing with the lamp.
        Canvas {
            anchors.fill: parent
            opacity: 0.9 + 0.1 * m.lamp
            onPaint: {
                const c = getContext("2d")
                c.reset()
                const g = c.createRadialGradient(75, 110, 4, 75, 110, 120)
                g.addColorStop(0, "#ffc46b")
                g.addColorStop(1, "#e8791f")
                c.fillStyle = g
                c.fillRect(0, 0, width, height)
                const v = c.createRadialGradient(75, 46, 60, 75, 46, 100)
                v.addColorStop(0, "#00000000")
                v.addColorStop(1, "#30000000")
                c.fillStyle = v
                c.fillRect(0, 0, width, height)
            }
            Component.onCompleted: requestPaint()
        }

        // The printed scale: pivot (75, 128), radius 100, 80 degrees.
        Canvas {
            id: scalePrint
            anchors.fill: parent
            onPaint: {
                const c = getContext("2d")
                c.reset()
                const px = 75, py = 128, r = 100
                const fam = "'" + Theme.fontFamily + "', sans-serif"
                const at = (fr, rad) => {
                    const a = m.degOf(fr) * Math.PI / 180
                    return [px + rad * Math.sin(a), py - rad * Math.cos(a)]
                }
                const sweep = (f0, f1) => [-Math.PI / 2 + m.degOf(f0) * Math.PI / 180,
                                           -Math.PI / 2 + m.degOf(f1) * Math.PI / 180]
                c.lineWidth = 1
                c.strokeStyle = m.scaleInk
                let a = sweep(0, 0.76)
                c.beginPath(); c.arc(px, py, r, a[0], a[1]); c.stroke()
                // The red band over 0, 3 px.
                c.strokeStyle = m.red
                c.lineWidth = 3
                a = sweep(0.76, 1)
                c.beginPath(); c.arc(px, py, r, a[0], a[1]); c.stroke()
                c.lineWidth = 1
                c.font = "7px " + fam
                c.textAlign = "center"
                c.textBaseline = "middle"
                for (let i = 0; i < m.marks.length; ++i) {
                    const hot = m.marks[i][0] >= 1
                    c.strokeStyle = hot ? m.red : m.scaleInk
                    c.fillStyle = c.strokeStyle
                    const p0 = at(m.marks[i][1], r), p1 = at(m.marks[i][1], r - 8)
                    c.beginPath(); c.moveTo(p0[0], p0[1]); c.lineTo(p1[0], p1[1]); c.stroke()
                    const t = at(m.marks[i][1], r + 8)
                    c.fillText((m.marks[i][0] > 0 ? "+" : "") + m.marks[i][0], t[0], t[1])
                    if (i === 0) continue
                    // A short tick half way to the previous mark.
                    const mid = (m.marks[i][1] + m.marks[i - 1][1]) / 2
                    const q0 = at(mid, r), q1 = at(mid, r - 4)
                    c.beginPath(); c.moveTo(q0[0], q0[1]); c.lineTo(q1[0], q1[1]); c.stroke()
                }
            }
            Component.onCompleted: requestPaint()
        }
        Text {
            x: 75 - width / 2; y: 62
            text: "VU"; color: m.scaleInk
            font { family: Theme.fontFamily; pixelSize: 8; weight: Font.Bold; letterSpacing: 1 }
        }
        Text {
            objectName: "as2aMeterCaption"
            anchors { right: parent.right; rightMargin: 6; bottom: parent.bottom; bottomMargin: 3 }
            text: !m.valid ? "NO DATA" : m.mode === 0 ? "GR" : "OUT"
            color: m.valid ? m.scaleInk : m.red
            font { family: Theme.fontFamily; pixelSize: 8; weight: Font.Bold; letterSpacing: 0.8 }
        }

        // The needle and its soft shadow; the pivot is below the window.
        Item {
            x: 77; y: 130
            rotation: m.needleDeg
            Rectangle { x: -0.75; y: -92; width: 1.5; height: 106; color: "#33000000" }
        }
        Item {
            objectName: "as2aNeedle"
            x: 75; y: 128
            rotation: m.needleDeg
            Rectangle { x: -0.75; y: -92; width: 1.5; height: 106; color: m.scaleInk }
        }

        // The glass: a gloss over the top, a thin streak; it never moves.
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#61ffffff" }
                GradientStop { position: 0.45; color: "#00ffffff" }
                GradientStop { position: 1.0; color: "#00ffffff" }
            }
        }
        Rectangle {
            x: 40; y: -30; width: 14; height: 170
            rotation: 28
            color: "#1affffff"
        }
        Rectangle { anchors.fill: parent; color: "transparent"; border.color: "#70000000" }
    }
}
