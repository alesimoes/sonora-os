// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Loudness goniometer: the stereo image as a scope of dots, left and
// right rotated 45 degrees so that a mono signal is a vertical line (mid, M),
// a signal in one channel a diagonal (L, R) and an out-of-phase signal a
// horizontal line (side, S). The graticule is the correlation guide: the
// vertical is +1 (mono), the horizontal is -1 (out of phase), the circle is
// full scale. The dots are the model's (persistence and auto-scale are its);
// the item draws them in the scene graph (goniometer_item.h), 2048 at most.
// With the engine gone the scope is empty and says so.
import QtQuick
import Sonora

Item {
    id: gonio
    // The source of the points: answers copyPoints() (goniometer_item.h).
    property QtObject source: null
    property bool live: false
    property color ink: "#aeb5ae"
    property int dotCount: dots.pointCount
    // The scope is square: the plot is the largest square that fits.
    readonly property real plot: Math.max(0, Math.min(width, height) - 2 * Theme.space3)

    Rectangle {
        anchors.centerIn: parent
        width: gonio.plot + 2 * Theme.space2; height: width
        radius: 4
        color: "#070a08"
        border.color: "#000000"
    }

    Item {
        id: field
        anchors.centerIn: parent
        width: gonio.plot; height: width

        Canvas {
            id: graticule
            objectName: "goniometerGraticule"
            anchors.fill: parent
            renderTarget: Canvas.Image
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const c = width / 2, r = width / 2 - 1
                ctx.lineWidth = 1
                // Full scale and half scale.
                ctx.strokeStyle = "#26402c"
                ctx.beginPath(); ctx.arc(c, c, r, 0, 2 * Math.PI); ctx.stroke()
                ctx.beginPath(); ctx.arc(c, c, r / 2, 0, 2 * Math.PI); ctx.stroke()
                // The L and R diagonals.
                ctx.beginPath()
                ctx.moveTo(c - r * 0.7071, c - r * 0.7071); ctx.lineTo(c + r * 0.7071, c + r * 0.7071)
                ctx.moveTo(c + r * 0.7071, c - r * 0.7071); ctx.lineTo(c - r * 0.7071, c + r * 0.7071)
                ctx.stroke()
                // Correlation +1 (mono) up, -1 (out of phase) across.
                ctx.strokeStyle = "#3f6b49"
                ctx.beginPath()
                ctx.moveTo(c, c - r); ctx.lineTo(c, c + r)
                ctx.moveTo(c - r, c); ctx.lineTo(c + r, c)
                ctx.stroke()
            }
        }

        Goniometer {
            id: dots
            objectName: "goniometerDots"
            anchors.fill: parent
            source: gonio.source
            live: gonio.live
            color: "#7fe08a"
            dotSize: Math.max(2, Math.min(3.5, gonio.plot / 120))
        }
        // About one frame in 60 Hz while the window is shown; it stops when
        // the window is hidden or the engine is gone.
        Timer {
            interval: 16
            repeat: true
            running: gonio.visible && gonio.live
            onTriggered: dots.refresh()
        }
        // An engine that is gone: nothing to draw, so say it.
        Connections {
            target: gonio
            function onLiveChanged() { if (!gonio.live) dots.refresh() }
        }

        component Tag: Text {
            color: "#5c8a66"
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold }
        }
        Tag { x: parent.width * 0.14 - width; y: parent.height * 0.14 - height; text: "L" }
        Tag { x: parent.width * 0.86; y: parent.height * 0.14 - height; text: "R" }
        Tag { x: parent.width / 2 + 4; y: 2; text: "M  +1 mono" }
        Tag { anchors { right: parent.right; rightMargin: 3; bottom: parent.verticalCenter } text: "S  -1 out of phase" }
    }

    Text {
        objectName: "goniometerOffline"
        anchors.centerIn: parent
        visible: !gonio.live
        text: "NO SIGNAL"
        color: "#4a5a4e"
        font { family: Theme.fontFamily; pixelSize: Theme.textBody; letterSpacing: 2; weight: Font.DemiBold }
    }
}
