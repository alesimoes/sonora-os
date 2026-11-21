// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band's gain reduction (docs/design/multiband-faceplate.md section 3.2):
// a thin vertical bar, 0 dB at the top and 24 dB at the foot, in the band's
// colour; the column writes its value (`readout`) beside the label. No
// value, no bar: a bar at zero would read as a band doing nothing. A bypassed band draws the well only. Past 18 dB the
// fill's lower end takes a 2 px cap in the alarm colour.
import QtQuick
import Sonora

Item {
    id: bar
    property bool valid: false
    property real value: 0          // dB of reduction, positive
    property color hue: Theme.accent
    property bool off: false
    readonly property real range: 24
    readonly property real fill: valid && !off ? Math.max(0, Math.min(range, value)) / range * well.height : 0
    readonly property string readout: !valid ? "--" : (value > 0.1 ? "-" : "") + value.toFixed(1) + " dB"

    implicitWidth: Theme.bandGrWidth
    implicitHeight: Theme.bandGrHeight
    Accessible.role: Accessible.ProgressBar
    Accessible.name: "Gain reduction"
    Accessible.description: valid ? value.toFixed(1) + " dB" : "no data"

    Rectangle {
        id: well
        objectName: "bandGrWell"
        width: Theme.bandGrWidth
        height: Theme.bandGrHeight
        radius: 2
        color: Theme.sunken
        border.color: bar.off ? Theme.borderStrong : Theme.borderSubtle
        Rectangle {
            objectName: "bandGrFill"
            x: 1
            y: 1
            width: parent.width - 2
            height: Math.max(0, bar.fill - 2)
            color: bar.hue
            Rectangle {
                visible: bar.value > 18 && parent.height > 2
                anchors.bottom: parent.bottom
                width: parent.width
                height: 2
                color: Theme.alarm
            }
        }
        Repeater {
            model: [6, 12, 18]
            Rectangle {
                required property var modelData
                y: well.height * modelData / bar.range
                width: parent.width
                height: 1
                color: Theme.borderStrong
            }
        }
    }
}
