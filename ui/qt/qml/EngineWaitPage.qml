// SPDX-License-Identifier: GPL-3.0-or-later
//
// The whole window on the appliance while the engine is not up yet
// (engine_wait.h). No meters, no tracks, nothing that could be mistaken for
// inputs: the interface has nothing from the engine to show, and says so.
// It has no controls; it attaches on its own the moment the engine answers.
import QtQuick
import Sonora

Rectangle {
    id: page
    width: 1280
    height: 720
    color: Theme.window

    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(760, page.width - 4 * Theme.space6)
        height: column.implicitHeight + 2 * Theme.space6
        color: Theme.panel
        radius: Theme.radius
        border { color: Theme.borderSubtle; width: 1 }

        Column {
            id: column
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space6 }
            spacing: Theme.space4

            Text {
                text: "SONORA"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 1.5 }
            }
            Text {
                objectName: "engineWaitTitle"
                width: column.width
                wrapMode: Text.WordWrap
                text: "Engine away: waiting for it"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                width: column.width
                spacing: Theme.space3
                Rectangle { width: 3; height: detailText.implicitHeight; color: Theme.caution; radius: 1 }
                Text {
                    id: detailText
                    objectName: "engineWaitDetail"
                    width: column.width - 3 - Theme.space3
                    wrapMode: Text.WordWrap
                    text: engineWait.detail
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.Bold }
                }
            }
            Text {
                width: column.width
                wrapMode: Text.WordWrap
                lineHeight: 1.2
                text: "Nothing can be recorded or played until the engine is running. This screen "
                      + "attaches to it as soon as it answers; there is nothing to do here."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }
    }
}
