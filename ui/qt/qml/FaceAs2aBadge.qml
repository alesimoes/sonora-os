// SPDX-License-Identifier: GPL-3.0-or-later
//
// Our own badge on the AS-2A faceplate: a 46 px round plate with a 2 px ring,
// the letters AS in bold, a short level line under them and a dot over them,
// engraved flat (a light arc upper left, a dark one lower right). No brand
// and no text of any maker. Decorative: no pointer events, hidden from
// accessibility.
import QtQuick
import Sonora

Item {
    id: bd
    property color ink: "#24262a"
    property color plate: "#cdd0d2"

    objectName: "as2aBadge"
    width: 46; height: 46
    enabled: false
    Accessible.ignored: true

    Canvas {
        anchors.fill: parent
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.fillStyle = bd.plate
            c.beginPath(); c.arc(23, 23, 23, 0, 2 * Math.PI); c.fill()
            c.strokeStyle = bd.ink
            c.lineWidth = 2
            c.beginPath(); c.arc(23, 23, 20, 0, 2 * Math.PI); c.stroke()
            c.lineWidth = 1
            c.strokeStyle = "#99ffffff"
            c.beginPath(); c.arc(23, 23, 22, Math.PI * 0.75, Math.PI * 1.5); c.stroke()
            c.strokeStyle = "#40000000"
            c.beginPath(); c.arc(23, 23, 22, Math.PI * 1.75, Math.PI * 2.5); c.stroke()
        }
        Component.onCompleted: requestPaint()
    }
    Rectangle { x: 21; y: 8; width: 4; height: 4; radius: 2; color: bd.ink }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 12
        text: "AS"
        color: bd.ink
        font { family: Theme.fontFamily; pixelSize: 17; weight: Font.Bold }
    }
    Rectangle { x: 9; y: 33; width: 28; height: 1.5; color: bd.ink }
}
