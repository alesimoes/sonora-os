// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two gain-reduction bars side by side, COMP and CEIL (ADR-0356 decision 4):
// the compressor's reduction and the true-peak ceiling's, each on its own
// 0 to 12 dB scale and each hanging from the top, so the bar grows as the
// stage works. They are two different things and are never added: a single
// meter that summed them hid which stage was working. A meter with no data
// shows an empty bar and "--", never a quiet zero.
import QtQuick
import Sonora

Item {
    id: bars
    // {valid, value} of each, from FaceBridge.meterValues by meter id.
    property var comp: ({ valid: false, value: 0 })
    property var ceil: ({ valid: false, value: 0 })
    property color ink: "#f0e8dc"
    readonly property real fullScaleDb: 12
    implicitWidth: 86
    implicitHeight: 110

    function fractionOf(m) {
        return m.valid === true ? Math.max(0, Math.min(1, m.value / fullScaleDb)) : 0
    }
    function textOf(m) { return m.valid === true ? m.value.toFixed(1) + " dB" : "--" }

    Row {
        anchors.fill: parent
        spacing: 12
        Repeater {
            model: [
                { name: "COMP", object: "faceGrComp", meter: bars.comp, what: "Compressor gain reduction" },
                { name: "CEIL", object: "faceGrCeil", meter: bars.ceil, what: "True-peak ceiling gain reduction" }
            ]
            delegate: Column {
                id: one
                required property var modelData
                width: (bars.width - 12) / 2
                height: bars.height
                spacing: 3
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: one.modelData.name
                    color: bars.ink
                    font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.2; weight: Font.DemiBold }
                }
                Rectangle {
                    objectName: one.modelData.object
                    width: Math.min(parent.width, 26)
                    height: bars.height - 32
                    anchors.horizontalCenter: parent.horizontalCenter
                    radius: 2
                    color: "#1b1917"
                    border.color: "#6b645b"
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: one.modelData.what
                    Accessible.description: bars.textOf(one.modelData.meter)
                    Rectangle {
                        objectName: one.modelData.object + "Fill"
                        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 2 }
                        height: (parent.height - 4) * bars.fractionOf(one.modelData.meter)
                        color: "#e3a23b"
                    }
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: bars.textOf(one.modelData.meter)
                    color: bars.ink
                    font { family: Theme.fontFamily; pixelSize: 9 }
                }
            }
        }
    }
}
