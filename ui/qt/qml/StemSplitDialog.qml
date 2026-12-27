// SPDX-License-Identifier: GPL-3.0-or-later
//
// Split into stems (ADR-0223): the method choice with its caveat (these are
// not ML separators), progress with Cancel, and a refusal or failure held in
// the alarm colour until dismissed. Cancel or failure adds no tracks.
import QtQuick
import Sonora

Item {
    id: dialog
    required property var shell
    required property var controller
    objectName: "stemSplitDialog"
    visible: false
    anchors.fill: parent
    z: 10

    function show() {
        controller.open()
        visible = true
    }
    function close() {
        if (controller.busy) return
        visible = false
    }

    Connections {
        target: dialog.controller
        function onSplit(tracks) {
            dialog.visible = false
            dialog.shell.say("Split into " + tracks + " stems as new tracks")
        }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: dialog.close()
    }

    Rectangle {
        anchors.centerIn: parent
        width: 480
        height: col.implicitHeight + 2 * Theme.space4
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Column {
            id: col
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space2

            Text {
                text: "Split into stems"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                spacing: Theme.space2
                Repeater {
                    model: dialog.controller.methods
                    SButton {
                        required property int index
                        required property string modelData
                        objectName: "stemMethod" + index
                        text: modelData
                        available: !dialog.controller.busy
                        active: dialog.controller.method === index
                        onClicked: dialog.controller.method = index
                    }
                }
            }
            Text {
                objectName: "stemCaveat"
                width: parent.width
                wrapMode: Text.WordWrap
                text: dialog.controller.caveat
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Rectangle {
                width: parent.width
                height: 8
                radius: 4
                color: Theme.borderStrong
                visible: dialog.controller.busy
                Rectangle {
                    width: parent.width * dialog.controller.progress
                    height: parent.height
                    radius: 4
                    color: Theme.text
                }
            }
            Text {
                objectName: "stemStatus"
                width: parent.width
                text: dialog.controller.status
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                objectName: "stemNotice"
                width: parent.width
                visible: text !== ""
                wrapMode: Text.WordWrap
                text: dialog.controller.notice
                color: Theme.alarm
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                spacing: Theme.space2
                SButton {
                    objectName: "stemStart"
                    text: "Split"
                    available: !dialog.controller.busy
                    onClicked: dialog.controller.start()
                }
                SButton {
                    objectName: "stemCancel"
                    text: dialog.controller.busy ? "Cancel" : "Close"
                    onClicked: dialog.controller.busy ? dialog.controller.cancel() : dialog.close()
                }
                SButton {
                    objectName: "stemDismiss"
                    visible: dialog.controller.notice !== ""
                    text: "Dismiss"
                    onClicked: dialog.controller.dismissNotice()
                }
            }
        }
    }
}
