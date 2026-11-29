// SPDX-License-Identifier: GPL-3.0-or-later
//
// The name plate at the foot of a channel strip (out of ChannelStrip.qml):
// the track's name, lit in the accent when the strip is selected, the
// group's colour along its top edge, and the hand on it: a click selects
// (Shift extends, Ctrl toggles), a double-click renames, a drag moves the
// strip. It reads the strip (`strip`) and owns none of its state.
import QtQuick
import Sonora

Rectangle {
    required property Item strip
    // The colour of the strip's group, a palette index, or -1.
    property int barColour: -1
    id: nameplate
    objectName: strip.isBus ? "" : "stripNamePlate" + strip.track
    height: 22
    radius: Theme.radiusSmall
    // As the Edit window's name plate: the accent, so a selected strip
    // is seen across a row of thirty.
    color: strip.selected ? Theme.accent : Theme.raised
    // The group's colour along the top edge; the name keeps its colour (ADR-0297).
    Rectangle {
        objectName: strip.isBus ? "" : "stripGroupBar" + strip.track
        visible: nameplate.barColour >= 0
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 4
        color: nameplate.barColour >= 0 ? Theme.paletteColour(nameplate.barColour) : "transparent"
    }
    Text {
        anchors.fill: parent
        anchors.margins: 2
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        text: strip.name
        color: strip.selected ? Theme.textOnAccent : Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
    MouseArea {
        objectName: strip.isBus ? "" : "stripName" + strip.track
        anchors.fill: parent
        enabled: !strip.isBus
        property real pressX: 0
        property bool dragged: false
        onPressed: (mouse) => { pressX = mouse.x; dragged = false }
        onPositionChanged: (mouse) => {
            if (!dragged && Math.abs(mouse.x - pressX) < 6) return
            dragged = true
            strip.nameDragged(mapToItem(strip.parent, mouse.x, 0).x)
        }
        onReleased: if (dragged) strip.nameDropped()
        // Pro Tools' name click: Shift extends, Ctrl toggles.
        onClicked: (mouse) => { if (!dragged) strip.session.clickTrack(strip.track, mouse.modifiers) }
        // As on the Edit window's track name: a double-click renames.
        onDoubleClicked: strip.shell.invoke("track.rename", strip.track)
    }
}
