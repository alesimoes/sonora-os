// SPDX-License-Identifier: GPL-3.0-or-later
//
// One crossover marker on AS Stereo Lock's frequency ribbon, with the fan
// line that ties it to the gap between two strips. Dragging it sideways is
// the crossover parameter (one gesture, one undo step); the wheel moves it
// 1/24 octave, the arrow keys 1 % of the range (Shift: 0.1 %); a double-click
// is the default. It stops 1/6 octave short of a neighbour, a display limit:
// the processor's own ordering rule wins.
import QtQuick
import Sonora

Item {
    id: mk
    required property FaceBridge face
    required property StereoLockMath math
    required property int index          // 0..4: crossover 1..5
    readonly property string key: math.xoverKey(index)
    readonly property real hz: math.hzOfPosition(face.now(key).position)
    readonly property bool hot: area.containsMouse || area.pressed || activeFocus
    // Where the strip boundary this marker fans out to sits, in panel pixels.
    property real boundaryX: 0
    property real ribbonTop: 100
    readonly property real centreX: math.xOfHz(hz)

    function neighbour(i) { return i < 0 || i > 4 ? 0 : math.hzOfPosition(face.now(math.xoverKey(i)).position) }
    function place(wantedHz) {
        const hzNow = math.markerHz(wantedHz, neighbour(index - 1), neighbour(index + 1))
        face.move(key, math.positionOfHz(hzNow))
    }
    function step(fraction) { face.move(key, Math.max(0, Math.min(1, face.now(key).position + fraction))) }

    objectName: "stereoLockMarker_" + index
    x: centreX - width / 2
    y: ribbonTop + 4
    width: 24; height: 24
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: "Crossover " + (index + 1)
    Accessible.description: math.hzText(hz)
    Keys.onLeftPressed: (e) => { face.begin(); step(e.modifiers & Qt.ShiftModifier ? -0.001 : -0.01); face.end() }
    Keys.onRightPressed: (e) => { face.begin(); step(e.modifiers & Qt.ShiftModifier ? 0.001 : 0.01); face.end() }

    // The fan line: from the marker's foot to the gap between the strips.
    Rectangle {
        readonly property real dx: mk.boundaryX - mk.centreX
        readonly property real dy: 146 - (mk.y + mk.height)
        x: mk.width / 2; y: mk.height
        width: Math.sqrt(dx * dx + dy * dy); height: 1
        transformOrigin: Item.TopLeft
        rotation: Math.atan2(dy, dx) * 180 / Math.PI
        color: "#3fd0c4"
        opacity: area.pressed ? 1 : 0.6
    }
    // The marker: a tab on the ribbon, 12 wide, the hit target 24.
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: 12; height: 24; radius: 2
        color: mk.hot ? "#7ff0e6" : "#3fd0c4"
        border.color: mk.activeFocus ? "#efe6c8" : "#171d21"
        border.width: mk.activeFocus ? 2 : 1
    }
    // The frequency while it is held.
    Rectangle {
        objectName: "stereoLockMarkerPill"
        visible: area.pressed
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.top; bottomMargin: 2 }
        width: pillText.implicitWidth + 12; height: 20; radius: 3
        color: "#10161a"
        Text {
            id: pillText
            anchors.centerIn: parent
            text: mk.math.hzText(mk.hz)
            color: "#3fd0c4"
            font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
        }
    }
    MouseArea {
        id: area
        objectName: "stereoLockMarkerArea_" + mk.index
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.SizeHorCursor
        preventStealing: true   // the panel scrolls under it
        onPressed: { mk.forceActiveFocus(); mk.face.begin() }
        onPositionChanged: (m) => {
            if (pressed) mk.place(mk.math.hzOfX(mk.mapToItem(mk.parent, m.x, 0).x))
        }
        onReleased: mk.face.end()
        onCanceled: mk.face.end()
        onDoubleClicked: mk.face.reset(mk.key)
        onWheel: (w) => {
            const octaves = (w.angleDelta.y > 0 ? 1 : -1) * (w.modifiers & Qt.ShiftModifier ? 1 / 240 : 1 / 24)
            mk.face.begin()
            mk.place(mk.hz * Math.pow(2, octaves))
            mk.face.end()
        }
    }
    Tip {
        scale: 1 / mk.face.drawScale
        transformOrigin: Item.Top
        text: "Crossover " + (mk.index + 1) + ": " + mk.math.hzText(mk.hz) + "\nDrag sideways. Double-click: default"
        shown: area.containsMouse && !area.pressed
        delay: 400
    }
}
