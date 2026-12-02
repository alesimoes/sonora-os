// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the click plays (ADR-0355): the Master, then the device's outputs and
// pairs, as a track's Out chooser lists them. Aux buses are not offered: the
// engine cannot feed one from the click. Escape or a click outside closes.
import QtQuick
import Sonora

Item {
    id: chooser
    property ClickModel click: null

    Rectangle {
        anchors.fill: parent
        color: Theme.shadow
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: chooser.click.closeChooser()
        }
    }

    Rectangle {
        id: panel
        objectName: "clickChooserPanel"
        anchors.centerIn: parent
        width: 260
        height: Math.min(parent.height - 2 * Theme.space4, list.count * 21 + title.height + 3 * Theme.space3)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        focus: chooser.visible
        Keys.onEscapePressed: chooser.click.closeChooser()

        Text {
            id: title
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
            text: "Click: output to"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
        ListView {
            id: list
            objectName: "clickChoiceList"
            anchors { left: parent.left; right: parent.right; top: title.bottom; bottom: parent.bottom
                      margins: Theme.space3 }
            clip: true
            spacing: 1
            boundsBehavior: Flickable.StopAtBounds
            model: chooser.click !== null ? chooser.click.choices : []
            delegate: Rectangle {
                required property var modelData
                required property int index
                objectName: "clickChoice" + index
                width: list.width
                height: 20
                radius: Theme.radiusSmall
                color: modelData.current ? Theme.accent : area.containsMouse ? Theme.hover : "transparent"
                Text {
                    anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: modelData.label
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                MouseArea {
                    id: area
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: chooser.click.chooseItem(index)
                }
            }
        }
    }
}
