// SPDX-License-Identifier: GPL-3.0-or-later
//
// The controls table of a plug-in's help (PluginHelpDialog): one block per
// control, its name and its key (the parameter id a preset or a script uses),
// its range and default, what it does and a tip. A column of blocks rather
// than a grid so a long description wraps at any width of the dialog.
import QtQuick
import Sonora

Column {
    id: table
    property var controls: []
    spacing: Theme.space2

    Repeater {
        model: table.controls
        delegate: Rectangle {
            required property var modelData
            required property int index
            objectName: "pluginHelpControl_" + modelData.key
            width: table.width
            height: body.implicitHeight + 2 * Theme.space2
            radius: Theme.radius
            color: index % 2 === 0 ? Theme.raised : "transparent"
            border.color: Theme.borderSubtle

            Column {
                id: body
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
                spacing: 2
                Flow {
                    width: parent.width
                    spacing: Theme.space2
                    Text {
                        text: modelData.label
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                    }
                    Text {
                        text: modelData.key
                        color: Theme.textSecondary
                        font { family: "monospace"; pixelSize: Theme.textSmall }
                    }
                    Text {
                        text: modelData.range + "  (default " + modelData.default + ")"
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: modelData.what
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Text {
                    width: parent.width
                    visible: modelData.tips !== ""
                    wrapMode: Text.Wrap
                    text: "Tip: " + modelData.tips
                    color: Theme.accent
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; italic: true }
                }
            }
        }
    }
}
