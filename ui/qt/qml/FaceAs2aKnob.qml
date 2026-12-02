// SPDX-License-Identifier: GPL-3.0-or-later
//
// A 72 px skirted black knob of the AS-2A faceplate, with its scale ring
// printed on the panel round it: skirt, body and cap are one Canvas (a
// gradient skirt with knurled rim, a dished body, a cap with two rings and a
// specular arc), the pointer turns with the value. The hand is Knob.qml's in
// its `plain` mode, so the drag, the wheel, the arrow keys, the focus ring,
// Alt-click and the tooltip are the generic panel's. The drawing is ours
// (QML Canvas only, no image); nothing is traced from a photograph.
//
// The item is 130 px square and its centre is the knob's: the scale ring
// (radius 44 ticks, radius 56 numerals) and the engraved name fit in it.
import QtQuick
import Sonora

Item {
    id: k
    required property FaceBridge face
    property string param: ""
    // Engraved under the knob.
    property string label: ""
    // Printed at the major ticks, least first.
    property var numerals: []
    property int ticks: 11
    property int majorEvery: 2
    // Index of a tick drawn longer (0 dB on GAIN); -1 for none.
    property int zeroTick: -1
    property color ink: "#24262a"
    property color inkSoft: "#5b5f64"

    readonly property real position: Math.max(0, Math.min(1, face.now(param).position))
    readonly property real angle: -135 + 270 * position
    readonly property bool hot: hover.hovered || hand.dragging

    objectName: "as2aKnob_" + param
    z: typer.visible ? 50 : 0
    width: 130
    height: 130
    enabled: face.has(param)
    opacity: enabled ? 1 : 0.45
    onHotChanged: { body.requestPaint(); ring.requestPaint() }
    onInkChanged: ring.requestPaint()

    // The scale ring: 270 degrees from 7 o'clock to 5 o'clock.
    Canvas {
        id: ring
        anchors.fill: parent
        onPaint: {
            const c = getContext("2d")
            c.reset()
            const cx = width / 2, cy = height / 2
            const fam = "'" + Theme.fontFamily + "', sans-serif"
            c.lineWidth = 1
            for (let i = 0; i < k.ticks; ++i) {
                const deg = -135 + 270 * i / Math.max(1, k.ticks - 1)
                const rad = deg * Math.PI / 180
                const major = i % k.majorEvery === 0
                const len = i === k.zeroTick ? 13 : major ? 10 : 6
                c.strokeStyle = k.inkSoft
                c.beginPath()
                c.moveTo(cx + 39 * Math.sin(rad), cy - 39 * Math.cos(rad))
                c.lineTo(cx + (39 + len) * Math.sin(rad), cy - (39 + len) * Math.cos(rad))
                c.stroke()
                const n = i / k.majorEvery
                if (major && n < k.numerals.length) {
                    c.fillStyle = k.hot ? "#000000" : k.ink
                    c.font = "bold 8px " + fam
                    c.textAlign = "center"
                    c.textBaseline = "middle"
                    c.fillText(k.numerals[n], cx + 56 * Math.sin(rad), cy - 56 * Math.cos(rad))
                }
            }
        }
        Component.onCompleted: requestPaint()
    }

    // Contact shadow; it closes up while the knob is held.
    Rectangle {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: hand.dragging ? 1 : 3
        width: 76; height: 76; radius: 38
        color: "#4d000000"
    }

    Canvas {
        id: body
        anchors.centerIn: parent
        width: 72; height: 72
        onPaint: {
            const c = getContext("2d")
            c.reset()
            const m = 36
            // Skirt.
            let g = c.createLinearGradient(0, 0, 0, 72)
            g.addColorStop(0, "#3a3c40")
            g.addColorStop(1, "#121315")
            c.fillStyle = g
            c.beginPath(); c.arc(m, m, 36, 0, 2 * Math.PI); c.fill()
            // Knurl: 48 short radial strokes at the rim.
            c.strokeStyle = "#55000000"
            c.lineWidth = 1
            for (let i = 0; i < 48; ++i) {
                const a = i * Math.PI / 24
                c.beginPath()
                c.moveTo(m + 31 * Math.sin(a), m - 31 * Math.cos(a))
                c.lineTo(m + 36 * Math.sin(a), m - 36 * Math.cos(a))
                c.stroke()
            }
            // Body, lit from the upper left.
            g = c.createRadialGradient(m - 8, m - 8, 2, m, m, 28)
            g.addColorStop(0, "#34363a")
            g.addColorStop(1, "#1b1c1e")
            c.fillStyle = g
            c.beginPath(); c.arc(m, m, 28, 0, 2 * Math.PI); c.fill()
            c.strokeStyle = k.hot ? "#6a6d72" : "#4a4d52"
            c.beginPath(); c.arc(m, m, 27.5, Math.PI, 2 * Math.PI); c.stroke()
            // Cap, two rings and a specular arc.
            c.fillStyle = "#202124"
            c.beginPath(); c.arc(m, m, 20, 0, 2 * Math.PI); c.fill()
            c.strokeStyle = "#14ffffff"
            for (const r of [15, 9]) { c.beginPath(); c.arc(m, m, r, 0, 2 * Math.PI); c.stroke() }
            c.strokeStyle = "#2effffff"
            c.lineWidth = 1.5
            c.beginPath(); c.arc(m, m, 17, Math.PI * 1.1, Math.PI * 1.1 + 70 * Math.PI / 180); c.stroke()
        }
        Component.onCompleted: requestPaint()
    }

    // The pointer, turning with the value.
    Item {
        anchors.fill: parent
        rotation: k.angle
        Rectangle {
            x: k.width / 2 - 1.5; y: k.height / 2 - 19
            width: 5; height: 17; radius: 1.5
            color: "#60000000"
        }
        Rectangle {
            objectName: "as2aKnobPointer_" + k.param
            x: k.width / 2 - 2; y: k.height / 2 - 20
            width: 4; height: 16; radius: 2
            color: hand.dragging ? "#ffffff" : "#f2f0ea"
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }

    Knob {
        id: hand
        objectName: "as2aKnobHand_" + k.param
        anchors.centerIn: parent
        plain: true
        diameter: 64
        tipScale: 1 / k.face.drawScale
        wheelEnabled: k.face.wheelEnabled
        accent: "#f2f0ea"
        position: k.position
        defaultPosition: k.face.spec(k.param).defaultPosition
        accessibleName: k.label !== "" ? k.label : k.face.spec(k.param).name
        accessibleValue: k.face.now(k.param).text
        valueText: k.face.now(k.param).text
        hintText: k.face.hint(k.param)
        onBegin: k.face.begin()
        onMoved: (p) => k.face.move(k.param, p)
        onEnd: k.face.end()
        onReset: k.face.reset(k.param)
        typeOnDoubleClick: true
        onTypeRequested: typer.begin()
    }
    FaceTyper {
        id: typer
        face: k.face
        param: k.param
        anchors.horizontalCenter: parent.horizontalCenter
        y: k.height / 2 - height / 2
    }

    Text {
        x: k.width / 2 - width / 2; y: k.height / 2 + 49
        text: k.label
        color: k.ink
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.4 }
    }
}
