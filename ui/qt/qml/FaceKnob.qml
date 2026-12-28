// SPDX-License-Identifier: GPL-3.0-or-later
//
// A knob of a hardware-style faceplate: the drawing is the panel's (a cast
// pointer knob, a knurled cylinder with a metal cap, a fluted bakelite skirt
// or a small trimmer), with its scale printed on the panel round it; the
// hand is Knob.qml's, in its `plain` mode, so the drag, the wheel, the keys,
// Alt-click and the tooltip are the generic panel's and are tested there. A
// double-click types a value (FaceTyper): a panel has no readout to click.
//
// `invert` turns the printed scale round against the parameter (a control
// printed 1 to 7 whose 7 is the parameter's least value).
import QtQuick
import Sonora

Item {
    id: fk
    required property FaceBridge face
    property string param
    // "pointer", "knurled", "fluted", "mini" or "cap" (a dark skirt under a
    // cap of `capColour`, the colour-coded knob of a console module).
    property string look: "pointer"
    property color capColour: "#a9b0b3"
    property int size: 54
    property bool invert: false
    // What is printed round it, least first, over the 270 degrees of travel.
    property var marks: []
    property color ink: "#2a2c2e"
    property int markPx: 12
    property real markRadius: size * 0.5 + 14
    // Numerals set along the radius (turned with it) or upright.
    property bool radialMarks: false
    property bool ticks: true
    // A number hangs away from the knob (left-aligned right of it, right-aligned
    // left of it, centred above and below), so it cannot cross the knob or a
    // tick whatever its width.
    property bool anchored: false
    property color pointerColour: "#f4f1e6"
    // A head's knob of one channel (FaceBridge.channelIdle): faded while
    // another channel plays, and a touch selects its own.
    property var channels: []
    readonly property bool idle: face.channelIdle(channels)

    readonly property real shown: {
        const p = face.now(param).position
        return invert ? 1 - p : p
    }
    readonly property real angle: -135 + 270 * Math.max(0, Math.min(1, shown))

    objectName: "face_" + param
    // Over the controls beside it while a value is being typed.
    z: typer.visible ? 50 : 0
    width: size
    height: size
    visible: face.has(param)

    // Faded when idle; the hand stays whole, so its tooltip can be read.
    Item {
        objectName: "faceDrawing"
        anchors.fill: parent
        opacity: fk.idle ? 0.32 : 1

        // The printed scale.
        Repeater {
            model: fk.marks
            Item {
                id: mark
                required property int index
                required property var modelData
                readonly property real deg: -135 + 270 * index / Math.max(1, fk.marks.length - 1)
                readonly property real rad: deg * Math.PI / 180
                x: fk.width / 2 + fk.markRadius * Math.sin(rad)
                y: fk.height / 2 - fk.markRadius * Math.cos(rad)
                Text {
                    x: fk.anchored && Math.sin(mark.rad) > 0.2 ? 0
                       : fk.anchored && Math.sin(mark.rad) < -0.2 ? -width : -width / 2
                    y: fk.anchored && Math.abs(Math.sin(mark.rad)) <= 0.2
                       ? (Math.cos(mark.rad) > 0 ? -height : 0) : -height / 2
                    rotation: fk.radialMarks ? mark.deg : 0
                    text: mark.modelData
                    color: fk.ink
                    font { family: Theme.fontFamily; pixelSize: fk.markPx; weight: Font.Bold }
                }
                Rectangle {
                    visible: fk.ticks
                    readonly property real inner: fk.size * 0.5 + 3
                    x: (inner - fk.markRadius) * Math.sin(mark.rad) - width / 2
                    y: -(inner - fk.markRadius) * Math.cos(mark.rad) - height / 2
                    width: 1.5; height: 5
                    rotation: mark.deg
                    color: fk.ink
                }
            }
        }

        // A soft shadow under the knob: it stands off the panel.
        Rectangle {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 2
            width: fk.size + 4; height: width; radius: width / 2
            color: "#40000000"
        }

        // Flutes of a bakelite skirt, behind its body.
        Repeater {
            model: fk.look === "fluted" ? 12 : 0
            Rectangle {
                required property int index
                readonly property real rad: (index * 30 + fk.angle) * Math.PI / 180
                width: fk.size * 0.3; height: width; radius: width / 2
                x: fk.width / 2 + fk.size * 0.38 * Math.sin(rad) - width / 2
                y: fk.height / 2 - fk.size * 0.38 * Math.cos(rad) - height / 2
                color: "#141414"
            }
        }

        Rectangle {
            id: body
            anchors.centerIn: parent
            width: fk.look === "fluted" ? fk.size * 0.86 : fk.size
            height: width
            radius: width / 2
            border.color: "#000000"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#3a3a3c" }
                GradientStop { position: 0.55; color: "#161617" }
                GradientStop { position: 1.0; color: "#0a0a0a" }
            }
        }

        // Knurling: light ticks round the rim of the cylinder, turning with it.
        Repeater {
            model: fk.look === "knurled" ? 28 : 0
            Rectangle {
                required property int index
                readonly property real deg: index * (360 / 28) + fk.angle
                readonly property real rad: deg * Math.PI / 180
                width: 1.5; height: fk.size * 0.11
                x: fk.width / 2 + fk.size * 0.43 * Math.sin(rad) - width / 2
                y: fk.height / 2 - fk.size * 0.43 * Math.cos(rad) - height / 2
                rotation: deg
                color: "#5a5a5c"
            }
        }

        // The cap: brushed metal on the knurled knob, a dished ring on the others.
        Rectangle {
            anchors.centerIn: parent
            visible: fk.look !== "mini"
            width: fk.size * (fk.look === "knurled" ? 0.66 : fk.look === "cap" ? 0.72 : 0.6)
            height: width
            radius: width / 2
            border.color: fk.look === "knurled" ? "#8a8c8f" : "#2c2c2e"
            gradient: Gradient {
                GradientStop { position: 0.0; color: fk.look === "knurled" ? "#f2f3f4"
                               : fk.look === "cap" ? Qt.lighter(fk.capColour, 1.2) : "#1c1c1d" }
                GradientStop { position: 1.0; color: fk.look === "knurled" ? "#a9abae"
                               : fk.look === "cap" ? Qt.darker(fk.capColour, 1.25) : "#2e2e30" }
            }
        }

        // The pointer, turning with the value.
        Item {
            anchors.fill: parent
            rotation: fk.angle
            // The wedge tab of a cast pointer knob stands proud of the skirt.
            Rectangle {
                visible: fk.look === "pointer"
                anchors.horizontalCenter: parent.horizontalCenter
                y: -4
                width: 9; height: 12; radius: 1
                color: "#101010"
                border.color: "#000000"
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: fk.look === "pointer" ? -2 : fk.look === "knurled" ? fk.size * 0.04 : 2
                width: fk.look === "mini" ? 2 : 2.5
                height: fk.look === "fluted" ? fk.size * 0.2 : fk.look === "knurled" ? fk.size * 0.44
                        : fk.look === "cap" ? fk.size * 0.38 : fk.size * 0.46
                radius: 1
                color: fk.look === "knurled" ? "#2a2a2c" : fk.pointerColour
            }
        }
    }

    Knob {
        id: hand
        objectName: "faceKnob_" + fk.param
        anchors.centerIn: parent
        plain: true
        diameter: fk.size - 12
        tipScale: 1 / fk.face.drawScale
        wheelEnabled: fk.face.wheelEnabled
        accent: "#f4f1e6"
        position: fk.shown
        defaultPosition: fk.invert ? 1 - fk.face.spec(fk.param).defaultPosition : fk.face.spec(fk.param).defaultPosition
        accessibleName: fk.face.spec(fk.param).name
        accessibleValue: fk.face.shownText(fk.param)
        valueText: fk.face.shownText(fk.param)
        hintText: (fk.idle ? "Not in the selected channel: a touch selects its channel\n" : "") + fk.face.hint(fk.param)
        onBegin: { fk.face.wakeChannel(fk.channels); fk.face.begin() }
        onMoved: (p) => fk.face.move(fk.param, fk.invert ? 1 - p : p)
        onEnd: fk.face.end()
        onReset: { fk.face.wakeChannel(fk.channels); fk.face.reset(fk.param) }
        typeOnDoubleClick: true
        onTypeRequested: typer.begin()
    }
    FaceTyper {
        id: typer
        face: fk.face
        param: fk.param
        anchors.horizontalCenter: parent.horizontalCenter
        y: fk.height / 2 - height / 2
    }
}
