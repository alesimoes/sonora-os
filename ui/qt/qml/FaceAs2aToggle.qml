// SPDX-License-Identifier: GPL-3.0-or-later
//
// A bat toggle of the AS-2A faceplate (MODE, METER, HP SC): a hex nut, a
// round bushing and a lever that leans up or down (80 ms), with what each
// end means printed beside it and its name under it. A click flips it, a
// drag past the middle switches, Space or Enter flip it while it has focus,
// the wheel steps it, Alt-click is the default. Bound to a two-step
// parameter (step 1 is up). The item is 44 x 104 and the nut is at its
// centre; the mouse area is the nut and its lever only.
import QtQuick
import Sonora

Item {
    id: tg
    required property FaceBridge face
    property string param: ""
    // Engraved under it, and at the two ends of the lever (7 px, soft).
    property string label: ""
    property string upLabel: ""
    property string downLabel: ""
    property color ink: "#24262a"
    property color inkSoft: "#5b5f64"
    property bool captions: true

    readonly property bool up: face.now(param).step === 1
    readonly property bool hot: area.containsMouse
    // The lever, as drawn: up leans one way, down the other (28 degrees).
    readonly property real leverDeg: up ? 28 : 152

    objectName: "as2aToggle_" + param
    width: 44
    height: 104
    enabled: face.has(param)
    opacity: enabled ? 1 : 0.45
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: label
    Accessible.description: label + ", " + face.now(param).text
    Accessible.checked: up
    Accessible.onToggleAction: tg.flip()

    function flip() { face.pick(param, up ? 0 : 1) }
    onHotChanged: nut.requestPaint()

    Text {
        visible: tg.captions
        x: 22 - width / 2; y: 12
        text: tg.upLabel
        color: tg.inkSoft
        font { family: Theme.fontFamily; pixelSize: 7; letterSpacing: 0.8 }
    }
    Text {
        visible: tg.captions
        x: 22 - width / 2; y: 78
        text: tg.downLabel
        color: tg.inkSoft
        font { family: Theme.fontFamily; pixelSize: 7; letterSpacing: 0.8 }
    }
    Text {
        x: 22 - width / 2; y: 94
        text: tg.label
        color: tg.ink
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.4 }
    }

    Canvas {
        id: nut
        x: 22 - 12; y: 52 - 12
        width: 24; height: 24
        onPaint: {
            const c = getContext("2d")
            c.reset()
            // Hex nut, 22 across.
            let g = c.createLinearGradient(0, 0, 24, 24)
            g.addColorStop(0, "#b5b8bb")
            g.addColorStop(1, "#8d9093")
            c.fillStyle = g
            c.strokeStyle = "#50000000"
            c.beginPath()
            for (let i = 0; i < 6; ++i) {
                const a = i * Math.PI / 3
                c.lineTo(12 + 11 * Math.cos(a), 12 + 11 * Math.sin(a))
            }
            c.closePath(); c.fill(); c.stroke()
            // Bushing, 14 across; 8 % brighter under the pointer.
            g = c.createRadialGradient(10, 10, 1, 12, 12, 7)
            g.addColorStop(0, tg.hot ? "#f4f6f7" : "#e6e8ea")
            g.addColorStop(1, tg.hot ? "#a9acb0" : "#9a9da1")
            c.fillStyle = g
            c.beginPath(); c.arc(12, 12, 7, 0, 2 * Math.PI); c.fill()
        }
        Component.onCompleted: requestPaint()
    }

    // The lever and its shadow; both turn about the bushing.
    Item {
        x: 22 + 2; y: 52 + 3
        rotation: tg.leverDeg
        Behavior on rotation { NumberAnimation { duration: 80; easing.type: Easing.OutQuad } }
        Rectangle { x: -3.5; y: -20; width: 7; height: 20; radius: 3.5; color: "#40000000" }
    }
    Item {
        objectName: "as2aToggleLever_" + tg.param
        x: 22; y: 52
        rotation: tg.leverDeg
        Behavior on rotation { NumberAnimation { duration: 80; easing.type: Easing.OutQuad } }
        Rectangle {
            x: -3.5; y: -20; width: 7; height: 20; radius: 3.5
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: "#e8eaec" }
                GradientStop { position: 1.0; color: "#9a9da1" }
            }
        }
        Rectangle {
            x: -4; y: -24; width: 8; height: 8; radius: 4
            border.color: "#70000000"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#f4f5f6" }
                GradientStop { position: 1.0; color: "#a2a5a9" }
            }
        }
    }

    Rectangle {
        objectName: "as2aFocusRing_" + tg.param
        x: 22 - 18; y: 52 - 18; width: 36; height: 36; radius: 18
        color: "transparent"
        border.width: 2
        border.color: Theme.accent
        visible: tg.activeFocus
    }

    MouseArea {
        id: area
        objectName: "as2aToggleArea_" + tg.param
        x: 0; y: 52 - 32; width: 44; height: 64
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        property bool dragged: false
        onPressed: dragged = false
        onPositionChanged: (m) => {
            if (!pressed) return
            const wantUp = m.y < height / 2
            if (wantUp !== tg.up) { dragged = true; tg.face.pick(tg.param, wantUp ? 1 : 0) }
        }
        onClicked: (m) => {
            if (m.modifiers & Qt.AltModifier) tg.face.reset(tg.param)
            else if (!dragged) tg.flip()
        }
    }
    WheelHandler {
        onWheel: (e) => tg.face.pick(tg.param, e.angleDelta.y > 0 ? 1 : 0)
    }
    Keys.onPressed: (e) => {
        if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
            tg.flip()
            e.accepted = true
        }
    }
    Tip {
        scale: 1 / tg.face.drawScale
        transformOrigin: Item.Top
        text: tg.face.spec(tg.param).name + ": " + tg.face.now(tg.param).text
              + (tg.face.help(tg.param) !== "" ? "\n" + tg.face.help(tg.param) : "")
        shown: area.containsMouse
        delay: 500
    }
}
