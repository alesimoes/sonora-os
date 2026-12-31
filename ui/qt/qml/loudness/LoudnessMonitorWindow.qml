// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Loudness (ADR-0354, docs/design/loudness-monitor.md): the loudness and
// stereo monitor in a window of its own, floating over the Edit or the Mix
// window like the Mix Assistant. The header drags it, the corner at the foot
// resizes it, the cross closes it (and puts the engine's tap back to Off, which
// costs nothing). Its place and size are kept by the Loader that hosts it
// (`mover`) while the program runs.
//
// The window shows and sends; it measures nothing. The readings come from the
// LoudnessModel, everything else from the monitor model, both through
// MonitorBinding. A refusal (no tap in this engine, a reset that failed) is
// held on the window until the model clears it.
import QtQuick
import Sonora
import ".."

Rectangle {
    id: win
    objectName: "loudnessMonitorWindow"
    property QtObject loudness: null
    property QtObject monitor: null
    // The item that moves: the Loader that hosts the window, which also keeps
    // its size as winW / winH. Standing alone, the window moves itself.
    property Item mover: win
    property alias binding: bind
    readonly property real minW: 760
    readonly property real minH: 520
    property real ownW: 920
    property real ownH: 620
    readonly property bool hosted: mover !== win && mover.winW !== undefined
    readonly property Item room: mover.parent ? mover.parent : null
    signal closeRequested()
    // The Reference view's model (ADR-0419); null where it is not wired, and
    // then there is no switch to it.
    readonly property QtObject refs: monitor !== null && monitor.reference !== undefined ? monitor.reference : null
    readonly property bool inReference: refs !== null && refs.viewMode === 1

    function clampW(w) { return Math.max(minW, room ? Math.min(w, room.width - 2 * Theme.space2) : w) }
    function clampH(h) { return Math.max(minH, room ? Math.min(h, room.height - 2 * Theme.space2) : h) }
    function setSize(w, h) {
        if (hosted) { mover.winW = clampW(w); mover.winH = clampH(h) }
        else { ownW = clampW(w); ownH = clampH(h) }
    }
    // Picks what the tap listens to (the strip menu's "Monitor loudness").
    function chooseSource(kind, sourceId) { bind.select(kind, sourceId) }
    function close() {
        bind.select("off", -1)
        closeRequested()
    }

    width: clampW(hosted ? mover.winW : ownW)
    height: clampH(hosted ? mover.winH : ownH)
    radius: Theme.radius
    color: Theme.window
    border.color: Theme.borderStrong
    // Over the strips: the clicks and the wheel stop here.
    MouseArea { anchors.fill: parent; hoverEnabled: true; onWheel: (w) => { w.accepted = true } }

    MonitorBinding {
        id: bind
        loudness: win.loudness
        monitor: win.monitor
    }
    // Opened with nothing chosen: listen to the master, the usual question.
    // The window being open is the engine's tap being on (ADR-0354).
    Component.onCompleted: {
        if (win.monitor !== null && win.monitor.open !== undefined)
            win.monitor.open = true
        if (bind.wired && bind.sourceKind === "off")
            bind.select("master", -1)
    }
    Component.onDestruction: if (win.monitor !== null && win.monitor.open !== undefined) win.monitor.open = false

    Rectangle {
        anchors { fill: parent; topMargin: 4; leftMargin: 4; rightMargin: -4; bottomMargin: -4 }
        radius: Theme.radius
        color: Theme.shadow
        z: -1
    }

    // --- header: the title drags the window, the cross closes it ---
    Rectangle {
        id: header
        objectName: "loudnessMonitorHeader"
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 36
        radius: Theme.radius
        color: Theme.panel
        MouseArea {
            anchors.fill: parent
            property point grab
            onPressed: (m) => grab = Qt.point(m.x, m.y)
            onPositionChanged: (m) => {
                const r = win.room
                if (r === null) return
                win.mover.x = Math.max(0, Math.min(r.width - win.width, win.mover.x + m.x - grab.x))
                win.mover.y = Math.max(0, Math.min(r.height - win.height, win.mover.y + m.y - grab.y))
            }
        }
        Text {
            id: title
            anchors { left: parent.left; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
            text: "AS Loudness"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold; letterSpacing: 1.5 }
        }
        MonitorSourceSelector {
            id: selector
            objectName: "loudnessSourceSelector"
            anchors { left: title.right; leftMargin: Theme.space4; right: views.left; rightMargin: Theme.space3
                      verticalCenter: parent.verticalCenter }
            height: 26
            // The source is the meters'; the reference view is the mix's.
            visible: !win.inReference
            sources: bind.sources
            kind: bind.sourceKind
            sourceId: bind.sourceId
            popupParent: win
            onChosen: (k, id) => bind.select(k, id)
        }
        Row {
            id: views
            anchors { right: closeButton.left; rightMargin: Theme.space3; verticalCenter: parent.verticalCenter }
            visible: win.refs !== null
            width: visible ? implicitWidth : 0
            SButton {
                objectName: "loudnessViewMeters"
                height: 24
                text: "Meters"
                active: !win.inReference
                onClicked: if (win.refs !== null) win.refs.viewMode = 0
            }
            SButton {
                objectName: "loudnessViewReference"
                height: 24
                text: "Reference"
                active: win.inReference
                onClicked: if (win.refs !== null) win.refs.viewMode = 1
            }
        }
        SButton {
            id: closeButton
            objectName: "loudnessMonitorClose"
            anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            text: "×"; implicitWidth: 22; implicitHeight: 22; bold: false
            onClicked: win.close()
        }
    }

    // --- a refusal the operator must see: held until the model clears it ---
    Rectangle {
        id: notice
        objectName: "loudnessMonitorNotice"
        readonly property string message: !bind.wired ? "The loudness monitor is not available in this build." : bind.refusal
        anchors { left: parent.left; right: parent.right; top: header.bottom; margins: Theme.space2 }
        height: message.length > 0 ? 24 : 0
        visible: message.length > 0
        radius: Theme.radiusSmall
        color: Theme.alarmSurface
        border.color: Theme.alarm
        Text {
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: notice.message
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    AsLoudnessFaceplate {
        id: plate
        objectName: "loudnessFaceplate"
        anchors { left: parent.left; right: parent.right; top: notice.bottom; bottom: parent.bottom
                  margins: Theme.space2 }
        b: bind
        visible: !win.inReference
    }
    Loader {
        anchors.fill: plate
        active: win.inReference
        sourceComponent: ReferenceView { refs: win.refs }
    }

    // --- the corner sets the size ---
    Item {
        id: grip
        objectName: "loudnessMonitorCorner"
        anchors { right: parent.right; bottom: parent.bottom }
        width: 18; height: 18
        z: 5
        Text {
            anchors { right: parent.right; bottom: parent.bottom; margins: 2 }
            text: "◢"
            color: corner.containsMouse || corner.pressed ? Theme.accent : Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        MouseArea {
            id: corner
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.SizeFDiagCursor
            property point start
            property real startW: 0
            property real startH: 0
            onPressed: (m) => {
                start = mapToItem(win, m.x, m.y)
                startW = win.width
                startH = win.height
            }
            onPositionChanged: (m) => {
                if (!pressed) return
                const p = mapToItem(win, m.x, m.y)
                win.setSize(startW + p.x - start.x, startH + p.y - start.y)
            }
        }
    }
}
