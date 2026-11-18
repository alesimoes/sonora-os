// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band's handle on FrequencyResponseView (docs/design/response-graphs.md
// section 3): a 12 px circle with a 24 x 24 px hit area. The view places it;
// it reports what the operator did and never changes a parameter itself.
//   drag          frequency and gain (Shift: a tenth of the travel)
//   wheel         Q
//   double-click  bypass the band
//   Alt-click     reset the band
// From the keyboard: arrows move frequency and gain, Ctrl+arrows Q, Space
// bypasses, Shift for the fine step.
import QtQuick
import Sonora

Item {
    id: node
    required property var band        // one entry of InsertModel::panelNodes
    property color bandColour: Theme.graphBand0
    property bool selected: false
    property bool readOnly: false
    property bool dragging: false
    readonly property bool hovered: area.containsMouse
    // The pointer in the plot's coordinates, while pressed, for the view.
    signal pressedAt(real x, real y)
    signal draggedTo(real x, real y, bool fine)
    signal released()
    signal wheeled(int steps)
    signal toggled()
    signal reset()
    signal stepped(int dx, int dy, bool fine, bool q)
    signal picked()

    width: 24
    height: 24
    activeFocusOnTab: !readOnly
    opacity: readOnly ? 0.5 : 1
    Accessible.role: Accessible.Slider
    Accessible.name: "Band " + band.number
    Accessible.description: Math.round(band.freq) + " Hz, " + (band.hasGain ? band.gain.toFixed(1) + " dB" : "no gain")
                            + (band.hasQ ? ", Q " + band.q.toFixed(1) : "") + (band.bypassed ? ", bypassed" : "")

    // Halo: hover 18 px at 25 %, selected 20 px ring at 50 %.
    Rectangle {
        anchors.centerIn: parent
        width: node.selected ? 20 : 18
        height: width
        radius: width / 2
        visible: !node.readOnly && (node.hovered || node.selected || node.dragging)
        color: node.selected ? "transparent" : Qt.rgba(node.bandColour.r, node.bandColour.g, node.bandColour.b, 0.25)
        border.width: node.selected ? 1.5 : 0
        border.color: node.dragging ? Theme.graphCurveSum
                                    : Qt.rgba(node.bandColour.r, node.bandColour.g, node.bandColour.b, 0.5)
    }
    // Focus ring: never removed, apart from the selected halo.
    Rectangle {
        anchors.centerIn: parent
        width: 24; height: 24; radius: 12
        visible: node.activeFocus
        color: "transparent"
        border { width: 2; color: Theme.accent }
    }
    Canvas {
        id: face
        anchors.centerIn: parent
        width: 14; height: 14
        property color ring: node.band.bypassed ? Theme.graphBypass : (node.selected ? Theme.graphText : node.bandColour)
        onRingChanged: requestPaint()
        Connections {
            target: node
            function onSelectedChanged() { face.requestPaint() }
            function onBandChanged() { face.requestPaint() }
        }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.beginPath()
            ctx.arc(7, 7, 5.5, 0, 2 * Math.PI)
            ctx.fillStyle = node.selected && !node.band.bypassed ? node.bandColour : Theme.graphNodeFace
            ctx.fill()
            ctx.lineWidth = 2
            // A bypassed band is a dashed ring: not a colour alone.
            ctx.setLineDash(node.band.bypassed ? [2, 2] : [])
            ctx.strokeStyle = ring
            ctx.stroke()
        }
    }
    // The band's number, clear of the curve: above a boost, below a cut.
    Text {
        text: node.band.number
        anchors.horizontalCenter: parent.horizontalCenter
        y: node.band.gain >= 0 ? -12 : parent.height + 8
        color: Theme.graphText
        font { family: Theme.fontFamily; pixelSize: 9; bold: true }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: !node.readOnly
        enabled: !node.readOnly
        cursorShape: Qt.SizeAllCursor
        acceptedButtons: Qt.LeftButton
        onPressed: (m) => {
            node.picked()
            if (m.modifiers & Qt.AltModifier) { node.reset(); return }
            node.dragging = true
            const p = mapToItem(node.parent, m.x, m.y)
            node.pressedAt(p.x, p.y)
        }
        onPositionChanged: (m) => {
            if (!node.dragging) return
            const p = mapToItem(node.parent, m.x, m.y)
            node.draggedTo(p.x, p.y, (m.modifiers & Qt.ShiftModifier) !== 0)
        }
        onReleased: { if (node.dragging) { node.dragging = false; node.released() } }
        onCanceled: { if (node.dragging) { node.dragging = false; node.released() } }
        onDoubleClicked: node.toggled()
        onWheel: (w) => { node.wheeled(w.angleDelta.y > 0 ? 1 : -1); w.accepted = true }
    }

    Keys.onPressed: (e) => {
        const fine = (e.modifiers & Qt.ShiftModifier) !== 0
        const q = (e.modifiers & Qt.ControlModifier) !== 0
        if (e.key === Qt.Key_Left) node.stepped(-1, 0, fine, q)
        else if (e.key === Qt.Key_Right) node.stepped(1, 0, fine, q)
        else if (e.key === Qt.Key_Up) node.stepped(0, 1, fine, q)
        else if (e.key === Qt.Key_Down) node.stepped(0, -1, fine, q)
        else if (e.key === Qt.Key_Space) node.toggled()
        else return
        e.accepted = true
    }
    onActiveFocusChanged: if (activeFocus) node.picked()
}
