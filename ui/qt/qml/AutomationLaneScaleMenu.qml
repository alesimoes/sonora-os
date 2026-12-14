// SPDX-License-Identifier: GPL-3.0-or-later
//
// The vertical scale of one automation lane (ADR-0364): the windows of values
// it can show, the current one marked. Opened by the scale button on the
// lane's header and by a right-click on the lane. Interface state only: it
// changes what the lane draws, never the session.
import QtQuick
import Sonora

Rectangle {
    id: menu
    property var model: null
    // While open the keys are the menu's: the profile binds Escape (tool.next),
    // which would otherwise take it and leave the menu up.
    property var shell: null
    onVisibleChanged: if (shell !== null) shell.setTextEntry(visible)
    property int track: -1
    property int lane: -1
    // The lane's current scale text, re-read when the menu opens.
    property string current: ""
    // Lane 1 is Pan, which has its own spans (percent of the range).
    readonly property bool isPan: lane === 1
    readonly property var choices: isPan
        ? [["pan25", "±25 %"], ["pan50", "±50 %"], ["pan100", "±100 %"]]
        : [["3", "±3 dB"], ["6", "±6 dB"], ["12", "±12 dB"], ["24", "±24 dB"],
           ["fit", "Fit"], ["full", "Full"]]

    function openAt(t, l, x, y) {
        track = t
        lane = l
        current = model !== null ? model.laneScaleText(t, l) : ""
        menu.x = Math.max(Theme.space1, Math.min(x, parent.width - width - Theme.space2))
        menu.y = Math.max(Theme.space1, Math.min(y, parent.height - height - Theme.space2))
        visible = true
        forceActiveFocus()  // so Escape closes it
    }
    function pick(key) {
        visible = false
        if (model !== null) model.setLaneSpan(track, lane, key)
    }

    objectName: "automationLaneScaleMenu"
    visible: false
    width: 132
    height: rows.implicitHeight + 2 * Theme.space1
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong
    Keys.onEscapePressed: visible = false

    Column {
        id: rows
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space1 }
        spacing: 2
        Text {
            leftPadding: Theme.space1
            text: "LANE SCALE"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
        }
        Repeater {
            model: menu.choices
            SButton {
                required property var modelData
                objectName: "laneScale_" + modelData[0]
                width: rows.width
                implicitHeight: 22
                alignLeft: true
                bold: false
                fontPx: Theme.textSmall
                text: modelData[1]
                active: menu.current === modelData[1]
                onClicked: menu.pick(modelData[0])
            }
        }
    }
}
