// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sheet metal of a hardware-style faceplate: a rack panel 900 wide at
// its design size, 3U (249) or 2U (166) high, painted or brushed top to
// bottom, with its rack ears (a strip each side with two bolts) when the
// unit has them, and slotted panel screws where the panel says. Everything
// the unit carries is a child, placed in design pixels.
import QtQuick
import Sonora

Rectangle {
    id: panel
    property color paintTop: "#cdd2cf"
    property color paintBottom: "#bcc2bf"
    property bool ears: true
    readonly property int earWidth: 26
    // [x, y] of each slotted screw, in design pixels.
    property var screws: []
    // The lettering colour of the panel, for its children.
    property color ink: "#2a2c2e"
    width: 900
    height: 249
    radius: 3
    border.color: "#30000000"
    gradient: Gradient {
        GradientStop { position: 0.0; color: panel.paintTop }
        GradientStop { position: 1.0; color: panel.paintBottom }
    }

    // The ears: the same sheet, set off by a hairline, two rack bolts each.
    Repeater {
        model: panel.ears ? 2 : 0
        Item {
            required property int index
            x: index === 0 ? 0 : panel.width - panel.earWidth
            width: panel.earWidth
            height: panel.height
            Rectangle {
                x: parent.index === 0 ? parent.width - 1 : 0
                width: 1; height: parent.height
                color: "#40000000"
            }
            Repeater {
                model: 2
                Rectangle {
                    required property int index
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: panel.height * (index === 0 ? 0.16 : 0.84) - height / 2
                    width: 16; height: 16; radius: 8
                    border.color: "#000000"
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#4a3a34" }
                        GradientStop { position: 1.0; color: "#120d0b" }
                    }
                }
            }
        }
    }

    Repeater {
        model: panel.screws
        Rectangle {
            required property var modelData
            x: modelData[0] - 4; y: modelData[1] - 4
            width: 8; height: 8; radius: 4
            border.color: "#55585b"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#f1f2f3" }
                GradientStop { position: 1.0; color: "#9fa2a6" }
            }
            Rectangle {
                anchors.centerIn: parent
                width: 7; height: 1.2
                rotation: 20 + (parent.modelData[0] * 7) % 120
                color: "#3a3d40"
            }
        }
    }
}
