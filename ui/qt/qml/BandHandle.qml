// SPDX-License-Identifier: GPL-3.0-or-later
//
// One crossover handle of the band strip (docs/design/multiband-faceplate.md
// section 3.1): a line across the plot with a grip at its top, dragged on the
// log axis. The limits are the model's (a third of an octave from its
// neighbours, inside its own range), so the handle stops against its
// neighbour and never pushes it. Keyboard: Left/Right a twelfth of an
// octave, Shift a third, Home/End the limits, double click the default; the
// wheel steps like Left/Right. The Hz pill under the handle is also a field:
// a click opens it, and a value the crossover cannot take stays open with
// the reason (a held notice, not a status line).
import QtQuick
import Sonora

Item {
    id: handle
    required property var inserts
    required property int crossIndex
    // The model's entry for this crossover (InsertModel::panelBands).
    required property var crossover
    required property real plotWidth
    required property real stripWidth
    // The pill sits in the names row instead of the axis row when it would
    // touch its neighbour's.
    property bool pillUp: false
    readonly property real pillWidth: pill.width
    readonly property real centreX: handle.x + handle.width / 2
    readonly property bool dragging: area.pressed
    readonly property bool lit: dragging || handle.activeFocus || area.containsMouse
    property bool editing: false
    property string problem: ""

    objectName: "bandHandle_" + crossIndex
    width: Theme.bandHandleHit
    height: Theme.bandStripHeight
    x: crossover.fraction * plotWidth - width / 2

    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: crossover.name
    Accessible.description: crossover.text

    function stepBy(octaves) { inserts.bandCrossoverStep(crossIndex, octaves) }

    Keys.onPressed: (e) => {
        const fine = (e.modifiers & Qt.ShiftModifier) ? 1 / 3 : 1 / 12
        switch (e.key) {
        case Qt.Key_Left: stepBy(-fine); break
        case Qt.Key_Right: stepBy(fine); break
        case Qt.Key_Home: inserts.bandCrossoverLimit(crossIndex, false); break
        case Qt.Key_End: inserts.bandCrossoverLimit(crossIndex, true); break
        default: return
        }
        e.accepted = true
    }

    Rectangle {
        objectName: "bandHandleLine_" + handle.crossIndex
        x: (handle.width - width) / 2
        y: 16
        width: 2
        height: Theme.bandPlotHeight
        color: handle.lit ? Theme.accent : Theme.text
    }
    Rectangle {
        id: grip
        objectName: "bandHandleGrip_" + handle.crossIndex
        x: (handle.width - width) / 2
        y: 16 - height / 2
        width: 12
        height: 16
        radius: 3
        color: handle.lit ? Theme.hover : Theme.raised
        border.color: handle.activeFocus ? Theme.accent : Theme.borderStrong
        border.width: handle.activeFocus ? 2 : 1
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: Qt.SizeHorCursor
        function hzAt(mouseX) {
            const x = mapToItem(handle.parent, mouseX, 0).x
            return 20 * Math.pow(1000, Math.max(0, Math.min(1, x / handle.plotWidth)))
        }
        onPressed: (m) => {
            handle.forceActiveFocus()
            handle.inserts.paramBegin()
        }
        onPositionChanged: (m) => { if (pressed) handle.inserts.bandCrossoverSet(handle.crossIndex, hzAt(m.x)) }
        onReleased: handle.inserts.paramEnd()
        onCanceled: handle.inserts.paramEnd()
        onDoubleClicked: handle.inserts.bandCrossoverReset(handle.crossIndex)
        onWheel: (w) => handle.stepBy(w.angleDelta.y > 0 ? 1 / 12 : -1 / 12)
    }

    // The value, in the axis row (or the names row), kept inside the strip.
    Rectangle {
        id: pill
        objectName: "bandHz_" + handle.crossIndex
        width: Math.max(label.implicitWidth, field.implicitWidth) + 8
        height: 16
        radius: 3
        x: Math.max(-handle.x, Math.min(handle.stripWidth - handle.x - width, (handle.width - width) / 2))
        y: handle.pillUp ? 0 : Theme.bandStripHeight - 16
        color: handle.dragging ? Theme.accent : Theme.panel
        border.color: handle.editing ? Theme.accent : "transparent"
        Text {
            id: label
            anchors.centerIn: parent
            visible: !handle.editing
            text: handle.crossover.text
            color: handle.dragging ? Theme.textOnAccent : Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        TextInput {
            id: field
            objectName: "bandHzField_" + handle.crossIndex
            anchors.centerIn: parent
            visible: handle.editing
            width: Math.max(40, implicitWidth)
            color: Theme.text
            selectionColor: Theme.accent
            selectedTextColor: Theme.textOnAccent
            horizontalAlignment: TextInput.AlignHCenter
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            onAccepted: {
                const why = handle.inserts.bandCrossoverType(handle.crossIndex, text)
                handle.problem = why
                if (why === "") handle.editing = false
            }
            Keys.onEscapePressed: { handle.editing = false; handle.problem = "" }
            onActiveFocusChanged: if (!activeFocus && handle.editing && handle.problem === "") handle.editing = false
        }
        MouseArea {
            anchors.fill: parent
            visible: !handle.editing
            cursorShape: Qt.IBeamCursor
            onClicked: {
                handle.problem = ""
                field.text = handle.crossover.text.replace(/ Hz$/, "")
                handle.editing = true
                field.forceActiveFocus()
                field.selectAll()
            }
        }
    }

    Rectangle {
        objectName: "bandHzProblem_" + handle.crossIndex
        visible: handle.editing && handle.problem.length > 0
        x: Math.max(-handle.x, Math.min(handle.stripWidth - handle.x - width, (handle.width - width) / 2))
        y: Theme.bandStripHeight - 16 - height - 2
        z: 5
        width: problemText.implicitWidth + 8
        height: problemText.implicitHeight + 4
        radius: 3
        color: Theme.alarmSurface
        border.color: Theme.alarm
        Text {
            id: problemText
            anchors.centerIn: parent
            text: handle.problem
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
