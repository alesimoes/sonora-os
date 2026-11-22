// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first-run question (ADR-0344 section 5), once, not modal: until it is
// answered the level is Off and nothing goes on the network.
import QtQuick
import Sonora

Rectangle {
    id: notice
    required property var updates
    visible: updates.askFirstRun
    width: 460
    height: body.implicitHeight + 2 * Theme.space3
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong

    Column {
        id: body
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space3 }
        spacing: Theme.space2
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: "Should Sonora tell you when a new version is out? It would ask the update server for one small signed file; the server sees only your network address and the time. You can change this in Preferences."
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Row {
            spacing: Theme.space1
            SButton {
                objectName: "updateFirstRunNotify"
                text: "Tell me"; implicitWidth: 100; implicitHeight: 26
                onClicked: notice.updates.answerFirstRun(1)
            }
            SButton {
                objectName: "updateFirstRunOff"
                text: "No, thanks"; implicitWidth: 100; implicitHeight: 26
                onClicked: notice.updates.answerFirstRun(0)
            }
        }
    }
}
