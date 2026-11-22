// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the operator must act on with two or more interfaces (ADR-0289): the
// missing-interface dialog on a session's open (Skip or Stop, the pattern of
// missing media), and a held banner for each interface lost mid-session.
// Neither is the 2.5 s status line; a banner stays until its close button.
import QtQuick
import Sonora

Item {
    id: layer
    required property QtObject ifaces
    readonly property bool notAnOverlay: true  // notices, not a window: OverlayWatch
    // Never in the way of the windows beneath, except where it draws.

    Column {
        objectName: "interfaceLostBanners"
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: Theme.space6 }
        spacing: Theme.space1
        Repeater {
            model: layer.ifaces.lostBanners
            Rectangle {
                id: banner
                required property string modelData
                required property int index
                objectName: "interfaceLost" + index
                width: Math.min(layer.width - 2 * Theme.space4, 560)
                height: bannerText.implicitHeight + 2 * Theme.space2
                radius: Theme.radius
                color: Theme.raised
                border.color: Theme.alarm
                Text {
                    id: bannerText
                    anchors { left: parent.left; right: close.left; verticalCenter: parent.verticalCenter; margins: Theme.space2 }
                    wrapMode: Text.Wrap
                    text: banner.modelData
                    color: Theme.alarm
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                }
                SButton {
                    id: close
                    objectName: "interfaceLostClose" + banner.index
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter; margins: Theme.space2 }
                    implicitWidth: 22; implicitHeight: 22
                    text: "×"
                    onClicked: layer.ifaces.dismissLost(banner.index)
                }
            }
        }
    }

    // Modal: the session is not usable until the operator chooses.
    Rectangle {
        anchors.fill: parent
        visible: layer.ifaces.missingOpen
        color: Theme.shadow
        MouseArea { anchors.fill: parent }
        Rectangle {
            objectName: "missingInterfaceDialog"
            anchors.centerIn: parent
            width: 480
            height: dialogColumn.implicitHeight + 2 * Theme.space3
            radius: Theme.radius
            color: Theme.panel
            border.color: Theme.borderStrong
            Column {
                id: dialogColumn
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
                spacing: Theme.space2
                Text {
                    text: "Interface not connected"
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
                }
                Text {
                    objectName: "missingInterfaceText"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: layer.ifaces.missingText
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Row {
                    spacing: Theme.space2
                    anchors.right: parent.right
                    SButton {
                        objectName: "missingInterfaceSkip"
                        implicitWidth: 80; implicitHeight: 26
                        text: "Skip"
                        onClicked: layer.ifaces.skip()
                    }
                    SButton {
                        objectName: "missingInterfaceStop"
                        implicitWidth: 80; implicitHeight: 26
                        text: "Stop"
                        onClicked: layer.ifaces.stop()
                    }
                }
            }
        }
    }
}
