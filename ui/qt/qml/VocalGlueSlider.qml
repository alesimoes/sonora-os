// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Vocal Glue window's slider (docs/design/vocal-glue-window.md 2.6): a
// 96 x 16 track with a 24 px hit area, filled in the accent, linear or
// logarithmic. It draws a value it is given and reports a gesture; it keeps
// no value of its own. A disabled slider is drawn in the tertiary colour and
// takes no gesture, so a control that is not applied never looks live.
import QtQuick
import Sonora

Item {
    id: s
    property real value: 0
    property real from: 0
    property real to: 1
    property bool log: false
    property bool enabledSlider: true
    property string label
    signal moved(real value)

    width: 96
    height: 24
    Accessible.role: Accessible.Slider
    Accessible.name: label

    readonly property real position: {
        if (to <= from) return 0
        const u = log && from > 0 ? Math.log(Math.max(value, from) / from) / Math.log(to / from)
                                  : (value - from) / (to - from)
        return Math.max(0, Math.min(1, u))
    }

    function valueAt(p) {
        const u = Math.max(0, Math.min(1, p))
        return log && from > 0 ? from * Math.pow(to / from, u) : from + u * (to - from)
    }

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: 6
        radius: 3
        color: Theme.sunken
        Rectangle {
            width: parent.width * s.position
            height: parent.height
            radius: 3
            color: s.enabledSlider ? Theme.accent : Theme.textTertiary
        }
    }
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        x: (parent.width - width) * s.position
        width: 10
        height: 16
        radius: 3
        color: s.enabledSlider ? Theme.textSecondary : Theme.textTertiary
    }
    MouseArea {
        anchors.fill: parent
        enabled: s.enabledSlider
        onPressed: (m) => s.moved(s.valueAt(m.x / width))
        onPositionChanged: (m) => { if (pressed) s.moved(s.valueAt(m.x / width)) }
    }
}
