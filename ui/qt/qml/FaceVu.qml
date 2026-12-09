// SPDX-License-Identifier: GPL-3.0-or-later
//
// The moving-coil meter of a hardware-style faceplate: a dark bevelled
// bezel, a cream dial printed -20 to +3 VU with the red zone over 0, and a
// needle. It shows what it is given in VU (`vu`): for gain reduction the
// owner gives minus the reduction, so the needle rests at 0 and falls as the
// unit works, as such a meter does; for a level the owner says what 0 VU is.
//
// With no data the needle lies against the left stop and the dial says so:
// a needle resting at a value would read as a signal (a control that lies).
// `off` is the meter switched off: the needle rests and the dial says OFF.
import QtQuick
import Sonora

Item {
    id: vu
    property bool valid: false
    property bool off: false
    property real value: 0          // VU, -20 to +3
    property string caption: ""     // what the needle reads, printed on the dial
    property string wordmark: ""
    implicitWidth: 192
    implicitHeight: 107

    // The printed scale is not linear in VU: the fraction of the arc of each mark.
    readonly property var scale_: [[-20, 0.0], [-10, 0.2], [-7, 0.33], [-5, 0.45], [-3, 0.58], [0, 0.76],
                                   [1, 0.84], [2, 0.92], [3, 1.0]]
    function fractionOf(v) {
        const s = scale_
        if (v <= s[0][0]) return 0
        for (let i = 1; i < s.length; ++i) {
            if (v <= s[i][0]) return s[i - 1][1] + (s[i][1] - s[i - 1][1]) * (v - s[i - 1][0]) / (s[i][0] - s[i - 1][0])
        }
        return 1
    }
    readonly property real half: 42
    function degOf(fraction) { return -half + 2 * half * fraction }
    // Past the left end of the scale: the needle on its stop.
    readonly property real restDeg: -half - 6
    readonly property real needleDeg: valid && !off ? degOf(fractionOf(value)) : restDeg
    readonly property string readout: off ? "meter off" : !valid ? "no data" : value.toFixed(1) + " VU"

    Accessible.role: Accessible.ProgressBar
    Accessible.name: "Meter" + (caption !== "" ? ", " + caption : "")
    Accessible.description: readout

    Rectangle {
        id: bezel
        anchors.fill: parent
        color: "#3f4345"
        border.color: "#1d1f20"
        // The lighter bevel on the right and bottom edges.
        Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 1 } width: 10; color: "#6c7173" }
        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 1 } height: 9; color: "#7b8082" }
    }
    Rectangle {
        id: dial
        objectName: "faceVuDial"
        x: Math.round(vu.width * 0.11); y: Math.round(vu.height * 0.15)
        width: Math.round(vu.width * 0.78); height: Math.round(vu.height * 0.68)
        clip: true
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#f4ebc6" }
            GradientStop { position: 1.0; color: "#e9dcae" }
        }
        // The needle's pivot is below the dial, as in the instrument.
        readonly property real px: width / 2
        readonly property real py: height * 1.6
        // The arc is capped so the end digits fit in the dial's width: on a
        // narrow dial the +1 +2 +3 labels would otherwise be pushed onto each other.
        readonly property real sweepSin: Math.sin(vu.half * Math.PI / 180)
        readonly property real arc: Math.min(height * 1.25,
            (width / 2 - numberEdge - numberPx * 0.7 - (numberBand - 1) * sweepSin) / sweepSin)
        // The numbers get their own band outside the ticks, at least 9 px
        // tall, and the needle stops short of it so it never strikes a digit.
        readonly property real numberPx: Math.max(9, Math.round(height * 0.14))
        readonly property real numberBand: numberPx + 4
        readonly property real numberEdge: 3     // clear space between a digit and the dial's edge

        Repeater {
            model: vu.scale_
            Item {
                id: m
                required property var modelData
                readonly property real rad: vu.degOf(modelData[1]) * Math.PI / 180
                readonly property bool hot: modelData[0] >= 0
                x: dial.px + dial.arc * Math.sin(rad)
                y: dial.py - dial.arc * Math.cos(rad)
                Rectangle {
                    x: -1; y: -1
                    width: 2; height: 5
                    rotation: vu.degOf(m.modelData[1])
                    color: m.hot ? "#a3211d" : "#2a2c2e"
                }
                Text {
                    id: num
                    objectName: "faceVuNumber"
                    // Pulled in from the dial's edges: the end marks sit near
                    // them. No mark carries a sign, as on a printed VU scale (20 10 7 5 3
                    // 0 1 2 3): the red ink says "over 0". A signed label is wider
                    // than the room the arc leaves between neighbours.
                    readonly property real nominal: dial.px + (dial.numberBand - 1 + dial.arc) * Math.sin(m.rad) - width / 2
                    x: Math.max(dial.numberEdge, Math.min(dial.width - dial.numberEdge - width, nominal)) - m.x
                    // Stays on the same radius when the edge pulled it sideways, so the
                    // needle's clearance to every digit is one number.
                    readonly property real across: x + m.x + width / 2 - dial.px
                    readonly property real radius: dial.arc + dial.numberBand - 1
                    y: dial.py - Math.sqrt(Math.max(0, radius * radius - across * across)) - m.y - height / 2
                    text: String(Math.abs(m.modelData[0]))
                    color: m.hot ? "#a3211d" : "#2a2c2e"
                    font { family: Theme.fontFamily; pixelSize: dial.numberPx; weight: Font.Bold }
                }
            }
        }
        Text {
            x: 6; anchors.bottom: parent.bottom; anchors.bottomMargin: 3
            text: "VU"; color: "#2a2c2e"
            font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold }
        }
        Text {
            anchors { right: parent.right; rightMargin: 6; bottom: parent.bottom; bottomMargin: 3 }
            text: "VU"; color: "#a3211d"
            font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold }
        }
        Text {
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 13 }
            text: vu.wordmark; color: "#2a2c2e"
            font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; italic: true; letterSpacing: 0.6 }
        }
        Text {
            objectName: "faceVuState"
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 3 }
            text: vu.off ? "OFF" : !vu.valid ? "NO DATA" : vu.caption
            color: !vu.valid && !vu.off ? "#a3211d" : "#2a2c2e"
            font { family: Theme.fontFamily; pixelSize: 8; weight: Font.Bold; letterSpacing: 0.8 }
        }
        Rectangle {
            id: needle
            objectName: "faceVuNeedle"
            x: dial.px - 0.75; y: dial.py - height
            width: 1.5; height: dial.arc + 1
            transformOrigin: Item.Bottom
            rotation: vu.needleDeg
            color: "#1a1a1a"
            // The movement's inertia, a tenth of a second or so.
            Behavior on rotation { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }
        }
    }
}
