// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sheet metal of a hardware-style faceplate: a rack panel 900 wide at
// its design size, 3U (249) or 2U (166) high, painted top to bottom and
// given its finish (flat paint, the fine horizontal grain of brushed
// aluminium, the dimples of a hammer finish, or the faint grain of matte
// paint; drawn once, from a fixed seed, so a panel looks the same each time).
// On a GPU the finish is a fragment shader (shaders/face_finish.frag) drawn
// once into a texture, so it costs nothing per frame; on the software scene
// graph, or where the shader did not bake, a Canvas draws the older version.
// It has its rack ears (a strip each side with two bolts) when the
// unit has them, and slotted panel screws where the panel says. Everything
// the unit carries is a child, placed in design pixels.
import QtQuick
import Sonora

Rectangle {
    id: panel
    property color paintTop: "#cdd2cf"
    property color paintBottom: "#bcc2bf"
    property bool ears: true
    readonly property int earWidth: 26
    // [x, y] of each slotted screw, in design pixels.
    property var screws: []
    // The lettering colour of the panel, for its children.
    property color ink: "#2a2c2e"
    // "paint", "brushed", "hammer" or "grain".
    property string finish: "paint"
    width: 900
    height: 249
    radius: 3
    border.color: "#30000000"
    gradient: Gradient {
        GradientStop { position: 0.0; color: panel.paintTop }
        GradientStop { position: 1.0; color: panel.paintBottom }
    }

    // The shader's finish is used only where a GPU scene graph runs it.
    readonly property bool gpu: GraphicsInfo.api !== GraphicsInfo.Software && GraphicsInfo.api !== GraphicsInfo.Unknown
    readonly property bool shaded: gpu && finishShader.status === ShaderEffect.Compiled
    readonly property real finishKind: finish === "brushed" ? 1 : finish === "hammer" ? 2 : 3

    Item {
        objectName: "facePanelFinish"
        anchors.fill: parent
        visible: panel.finish !== "paint"
        onVisibleChanged: if (visible) panel.refreshFinish()

        ShaderEffect {
            id: finishShader
            objectName: "facePanelShader"
            width: panel.width; height: panel.height
            visible: panel.gpu
            property vector2d size: Qt.vector2d(width, height)
            property real kind: panel.finishKind
            property real seed: 26.1129
            fragmentShader: "qrc:/sonora/shaders/face_finish.frag.qsb"
            onStatusChanged: if (status === ShaderEffect.Compiled) panel.refreshFinish()
        }
        // Drawn once, at twice the design size, then only shown.
        ShaderEffectSource {
            id: finishTexture
            objectName: "facePanelFinishTexture"
            anchors.fill: parent
            visible: panel.shaded
            sourceItem: finishShader
            hideSource: panel.shaded
            live: false
            textureSize: Qt.size(panel.width * 2, panel.height * 2)
        }
        Canvas {
            id: surface
            anchors.fill: parent
            visible: !panel.shaded
            renderTarget: Canvas.Image
            onVisibleChanged: requestPaint()
            property string finish: panel.finish
            onFinishChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                // A small generator with a fixed seed: the same panel every time.
                let seed = 20261129
                const rnd = () => { seed = (seed * 1664525 + 1013904223) % 4294967296; return seed / 4294967296 }
                if (panel.finish === "brushed") {
                    for (let y = 0; y < height; ++y) {
                        const shade = rnd()
                        ctx.fillStyle = shade > 0.5 ? Qt.rgba(1, 1, 1, 0.05 + 0.07 * rnd()) : Qt.rgba(0, 0, 0, 0.03 + 0.05 * rnd())
                        const from = rnd() * width * 0.3
                        ctx.fillRect(from, y, width - from - rnd() * width * 0.3, 1)
                    }
                } else if (panel.finish === "hammer") {
                    for (let i = 0; i < 1500; ++i) {
                        const x = rnd() * width, y = rnd() * height, r = 1.5 + rnd() * 3.5
                        ctx.fillStyle = rnd() > 0.5 ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.07)
                        ctx.beginPath(); ctx.ellipse(x - r, y - r * 0.7, 2 * r, 1.4 * r); ctx.fill()
                    }
                } else if (panel.finish === "grain") {
                    for (let i = 0; i < 5000; ++i) {
                        ctx.fillStyle = rnd() > 0.5 ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.05)
                        ctx.fillRect(rnd() * width, rnd() * height, 1, 1)
                    }
                }
            }
        }
    }

    function refreshFinish() {
        if (shaded || (gpu && finishShader.status === ShaderEffect.Compiled)) finishTexture.scheduleUpdate()
    }
    onFinishChanged: refreshFinish()
    onWidthChanged: refreshFinish()
    onHeightChanged: refreshFinish()
    Component.onCompleted: refreshFinish()

    // The ears: the same sheet, set off by a hairline, two rack bolts each.
    Repeater {
        model: panel.ears ? 2 : 0
        Item {
            required property int index
            x: index === 0 ? 0 : panel.width - panel.earWidth
            width: panel.earWidth
            height: panel.height
            Rectangle {
                x: parent.index === 0 ? parent.width - 1 : 0
                width: 1; height: parent.height
                color: "#40000000"
            }
            Repeater {
                model: 2
                Rectangle {
                    required property int index
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: panel.height * (index === 0 ? 0.16 : 0.84) - height / 2
                    width: 16; height: 16; radius: 8
                    border.color: "#000000"
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#4a3a34" }
                        GradientStop { position: 1.0; color: "#120d0b" }
                    }
                }
            }
        }
    }

    Repeater {
        model: panel.screws
        Rectangle {
            required property var modelData
            x: modelData[0] - 4; y: modelData[1] - 4
            width: 8; height: 8; radius: 4
            border.color: "#55585b"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#f1f2f3" }
                GradientStop { position: 1.0; color: "#9fa2a6" }
            }
            Rectangle {
                anchors.centerIn: parent
                width: 7; height: 1.2
                rotation: 20 + (parent.modelData[0] * 7) % 120
                color: "#3a3d40"
            }
        }
    }
}
