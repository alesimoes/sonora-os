// SPDX-License-Identifier: GPL-3.0-or-later
//
// A head's cabinet shell: handle, covered box with its grain, corner caps and
// feet. 900 x 314 at design size; `box` is the covered part (a compact head
// gives a smaller one). Painted once. The panel's controls are placed over it.
import QtQuick
import Sonora

Item {
    id: shell
    property rect box: Qt.rect(18, 20, 864, 278)
    property color tolex: "#1b1a19"
    property color grain: "#2b2a28"
    property bool corners: true

    width: 900
    height: 314

    // The handle and its two brass ends.
    Rectangle {
        x: shell.box.x + shell.box.width / 2 - 90; y: shell.box.y - 18
        width: 180; height: 28; radius: 9
        color: "transparent"
        border.color: "#0b0b0b"; border.width: 10
    }
    Repeater {
        model: [-104, 74]
        Rectangle {
            required property int modelData
            x: shell.box.x + shell.box.width / 2 + modelData; y: shell.box.y - 6
            width: 30; height: 10
            color: "#a98d4c"
        }
    }
    Rectangle {
        x: shell.box.x; y: shell.box.y
        width: shell.box.width; height: shell.box.height
        radius: 12
        color: shell.tolex
        border.color: "#000000"; border.width: 2
        Canvas {
            anchors { fill: parent; margins: 6 }
            renderTarget: Canvas.Image
            property color grain: shell.grain
            onGrainChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = grain
                for (let y = 0; y < height; y += 6)
                    for (let x = 0; x < width; x += 6) {
                        ctx.fillRect(x + 1, y + 1, 1.6, 1.6)
                        ctx.fillRect(x + 4, y + 4, 1.3, 1.3)
                    }
            }
        }
    }
    Repeater {
        model: shell.corners ? 4 : 0
        Rectangle {
            required property int index
            x: index % 2 === 0 ? shell.box.x + 2 : shell.box.x + shell.box.width - 30
            y: index < 2 ? shell.box.y + 2 : shell.box.y + shell.box.height - 30
            width: 28; height: 28; radius: 8
            color: "#0b0b0b"
            border.color: "#6b6e73"
        }
    }
    Repeater {
        model: [52, shell.box.width - 82]
        Rectangle {
            required property real modelData
            x: shell.box.x + modelData; y: shell.box.y + shell.box.height
            width: 30; height: 8; radius: 3
            color: "#0b0b0b"
        }
    }
}
