// SPDX-License-Identifier: GPL-3.0-or-later
//
// The product's name and version, what is happening now, and how far along it
// is as a row of lamps. Shared by the launch window and the loading card over
// the application; it has nothing to focus.
import QtQuick
import Sonora

Rectangle {
    id: card
    property string productName
    property string version
    property string stage
    // 0 to 1.
    property real progress: 0
    // Whatever the user of the card puts under the bar.
    default property alias extra: extras.data
    readonly property int lamps: 32

    width: 560
    height: column.implicitHeight + 2 * Theme.space6
    color: Theme.panel
    radius: Theme.radius
    border { color: Theme.borderSubtle; width: 1 }

    Column {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space6 }
        spacing: Theme.space4

        Text {
            objectName: "loadingProduct"
            text: card.productName.toUpperCase()
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: 2 * Theme.textTitle; weight: Font.Bold; letterSpacing: 6 }
        }
        Text {
            objectName: "loadingVersion"
            width: column.width
            elide: Text.ElideRight
            text: "Version " + card.version
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Row {
            id: bar
            objectName: "loadingBar"
            spacing: 3
            Repeater {
                model: card.lamps
                Rectangle {
                    required property int index
                    width: (column.width - (card.lamps - 1) * bar.spacing) / card.lamps
                    height: 8
                    radius: 1
                    color: index < Math.round(card.progress * card.lamps) ? Theme.accent : Theme.borderSubtle
                }
            }
        }
        Text {
            objectName: "loadingStage"
            width: column.width
            elide: Text.ElideRight
            text: card.stage
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Column {
            id: extras
            width: column.width
        }
    }
}
