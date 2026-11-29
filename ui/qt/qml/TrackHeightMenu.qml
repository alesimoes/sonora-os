// SPDX-License-Identifier: GPL-3.0-or-later
//
// The named track heights of the Edit window, for one track: mini, small,
// medium, large, jumbo, extreme, and "fit" (the selected tracks share the
// track area). The row's own height is marked. A plain click sizes that
// track; with Ctrl or Alt every track (Pro Tools' Option); with Shift as
// well, the selected tracks. A refusal is the model's held notice.
import QtQuick
import Sonora

Rectangle {
    id: menu
    // TrackViewModel.
    property var views: null
    property int track: -1
    readonly property var presets: ["mini", "small", "medium", "large", "jumbo", "extreme"]
    // Re-read when the menu opens: heightOf is a call, not a property.
    property string current: ""

    function openAt(t, x, y) {
        track = t
        current = views !== null ? views.heightOf(t) : ""
        menu.x = Math.max(Theme.space1, Math.min(x, parent.width - width - Theme.space2))
        menu.y = Math.max(Theme.space1, Math.min(y, parent.height - height - Theme.space2))
        visible = true
    }
    function pick(preset, modifiers) {
        visible = false
        if (views === null) return
        const all = (modifiers & (Qt.ControlModifier | Qt.AltModifier)) !== 0
        if (preset === "fit" || (all && (modifiers & Qt.ShiftModifier))) views.setSelectedHeightsHeld(track, preset)
        else if (all) views.setAllHeightsHeld(preset)
        else views.setHeightHeld(track, preset)
    }

    objectName: "trackHeightMenu"
    visible: false
    width: 176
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
            text: "TRACK HEIGHT"
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
        }
        Repeater {
            model: menu.presets
            SButton {
                required property string modelData
                objectName: "trackHeight_" + modelData
                width: rows.width
                implicitHeight: 22
                alignLeft: true
                bold: false
                fontPx: Theme.textSmall
                text: modelData.charAt(0).toUpperCase() + modelData.slice(1)
                active: menu.current === modelData
                onClicked: (m) => menu.pick(modelData, m.modifiers)
            }
        }
        Rectangle { width: rows.width; height: 1; color: Theme.borderSubtle }
        SButton {
            objectName: "trackHeight_fit"
            width: rows.width
            implicitHeight: 22
            alignLeft: true
            bold: false
            fontPx: Theme.textSmall
            text: "Fit selected to window"
            onClicked: (m) => menu.pick("fit", m.modifiers)
        }
        Text {
            width: rows.width
            leftPadding: Theme.space1
            wrapMode: Text.Wrap
            text: "Ctrl or Alt: every track. With Shift: the selected tracks."
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
    }
}
