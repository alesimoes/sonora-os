// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rulers at the top of the Edit window (out of EditWindow.qml): the
// time rulers, the conductor rows (tempo, meter) and the markers, each a
// name in the header column and its scene-graph ruler beside it. It reads
// the window (`edit`) and owns no state of its own.
import QtQuick
import Sonora

Column {
    required property Item edit
    id: rulers
    Repeater {
        model: ["Timecode", "Bars|Beats", "Min:Secs"]
        Item {
            required property int index
            required property string modelData
            width: rulers.width
            height: Theme.rulerHeight
            Rectangle {
                width: Theme.trackHeaderWidth; height: parent.height
                color: Theme.panel
                Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
                Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
                Text {
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: modelData
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                }
            }
            Ruler {
                objectName: "ruler" + index
                x: Theme.trackHeaderWidth
                width: parent.width - Theme.trackHeaderWidth
                height: parent.height
                session: edit.session
                format: index
                MouseArea { anchors.fill: parent; onClicked: (m) => edit.session.rulerClick(m.x) }
                // Loop (neutral) and punch (record colour) ranges, hidden when unset.
                Rectangle {
                    objectName: "loopBand" + index
                    visible: edit.transport !== null && edit.transport.loopSet
                    x: visible ? edit.transport.loopStartSeconds * edit.rollPixelsPerSecond : 0
                    width: visible ? (edit.transport.loopEndSeconds - edit.transport.loopStartSeconds) * edit.rollPixelsPerSecond : 0
                    height: 4
                    anchors.bottom: parent.bottom
                    color: Theme.textSecondary
                    opacity: 0.8
                }
                Rectangle {
                    objectName: "punchBand" + index
                    visible: edit.transport !== null && edit.transport.punchSet
                    x: visible ? edit.transport.punchStartSeconds * edit.rollPixelsPerSecond : 0
                    width: visible ? (edit.transport.punchEndSeconds - edit.transport.punchStartSeconds) * edit.rollPixelsPerSecond : 0
                    height: 4
                    anchors.top: parent.top
                    color: Theme.record
                    opacity: 0.8
                }
                // Option-drag sets pre/post-roll; plain press falls through above.
                RollDragArea {
                    anchors.fill: parent
                    session: edit.session
                    maths: edit.rollMaths
                    pixelsPerSecond: edit.rollPixelsPerSecond
                }
            }
        }
    }
    // Tempo and Meter, from the session's tempo map: what the bars and
    // the grid above and below are read through. A click puts the
    // insertion point there, as on the time rulers; a change is edited
    // with Tempo… in the Edit menu.
    Repeater {
        model: ["Tempo", "Meter"]
        Item {
            required property int index
            required property string modelData
            width: rulers.width
            height: Theme.rulerHeight
            Rectangle {
                width: Theme.trackHeaderWidth; height: parent.height
                color: Theme.panel
                Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
                Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
                Text {
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: modelData
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
                }
            }
            ConductorRuler {
                id: conductorRuler
                objectName: index === 0 ? "tempoRuler" : "meterRuler"
                x: Theme.trackHeaderWidth
                width: parent.width - Theme.trackHeaderWidth
                height: parent.height
                session: edit.session
                kind: index
                MouseArea { anchors.fill: parent; onClicked: (m) => edit.session.rulerClick(m.x) }
                // Editing on the ruler (ADR-0140), ui/conductor/qt's editor laid
                // over it; where that module is not built, the click above stays.
                Component.onCompleted: {
                    if (editorQml === "") return
                    const e = Qt.createQmlObject(editorQml, conductorRuler, "qrc:/sonora/qml/ConductorRulerEdit.qml")
                    e.objectName = objectName + "Edit"
                    e.session = edit.session
                    e.shell = edit.shell
                    e.ruler = conductorRuler
                    e.host = edit
                }
            }
        }
    }
    // The tempo track (tempo.track): the map as a line, a ramp a slope.
    // Edited with Tempo… (tempo.edit) at the insertion point or on the
    // selected range; a click puts the insertion point there.
    Item {
        objectName: "tempoTrack"
        visible: edit.session.tempoTrackShown
        width: rulers.width
        height: visible ? 56 : 0
        Rectangle {
            width: Theme.trackHeaderWidth; height: parent.height
            color: Theme.panel
            Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
            Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
            Text {
                anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                text: "Tempo Track"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
            }
        }
        ConductorRuler {
            objectName: "tempoTrackLine"
            x: Theme.trackHeaderWidth
            width: parent.width - Theme.trackHeaderWidth
            height: parent.height
            session: edit.session
            kind: 2
            MouseArea { anchors.fill: parent; onClicked: (m) => edit.session.rulerClick(m.x) }
        }
    }
    // Markers: a click on one selects it, Alt-click clears it, as
    // Option-click does in Pro Tools; "+" adds one, as Enter does.
    Item {
        width: rulers.width
        height: Theme.rulerHeight
        Rectangle {
            width: Theme.trackHeaderWidth; height: parent.height
            color: Theme.panel
            Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.borderSubtle }
            Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.borderSubtle }
            SButton {
                objectName: "markerAdd"
                anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                text: "+"; implicitWidth: 20; implicitHeight: 16; fontPx: Theme.textSmall
                onClicked: edit.shell.invoke("marker.add", -1)
            }
            Text {
                anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                text: "Markers"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
            }
        }
        MarkerRuler {
            objectName: "markerRuler"
            x: Theme.trackHeaderWidth
            width: parent.width - Theme.trackHeaderWidth
            height: parent.height
            session: edit.session
            // A click selects the marker's section (Space plays it), a drag
            // moves it, a drag on a lower edge sets its start or end, a
            // right click opens its menu.
            MouseArea {
                id: markerMouse
                property var grabbed: ({})
                property real pressX: 0
                property bool dragging: false
                property bool overEdge: false
                function landing(x) { return grabbed.x + x - pressX }
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled: true
                cursorShape: overEdge || (dragging && grabbed.grip !== "move")
                             ? Qt.SizeHorCursor : Qt.ArrowCursor
                onPressed: (m) => {
                    grabbed = edit.session.markerAt(m.x, m.y, height)
                    pressX = m.x
                    dragging = false
                    if (m.button === Qt.RightButton && grabbed.id !== undefined)
                        edit.showMarkerMenu(grabbed.id, markerMouse, m.x, m.y)
                }
                onPositionChanged: (m) => {
                    if (!pressed) {
                        const at = edit.session.markerAt(m.x, m.y, height)
                        overEdge = at.grip !== undefined && at.grip !== "move"
                        return
                    }
                    if (pressedButtons === Qt.LeftButton && grabbed.id !== undefined
                            && Math.abs(m.x - pressX) >= 4) dragging = true
                }
                onCanceled: dragging = false
                onReleased: (m) => { if (dragging) edit.session.dropMarker(grabbed.id, landing(m.x), grabbed.grip) }
                onClicked: (m) => {
                    if (!dragging && m.button === Qt.LeftButton)
                        edit.session.markerRulerClick(m.x, (m.modifiers & Qt.AltModifier) !== 0)
                }
                Rectangle {
                    objectName: "markerDragLine"
                    visible: markerMouse.pressed && markerMouse.dragging
                    x: visible ? markerMouse.landing(markerMouse.mouseX) : 0
                    width: 2
                    height: parent.height
                    color: Theme.accent
                }
            }
        }
    }
}
