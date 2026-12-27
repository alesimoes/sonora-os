// SPDX-License-Identifier: GPL-3.0-or-later
//
// A job of the mix agent waits for the operator and the Mix Agent window is
// closed: one line that says so, with the button that opens it. Without it
// nothing on the screen tells the operator that the agent is held.
import QtQuick
import Sonora

Item {
    id: pill
    // The AgentPanelController.
    required property var controller
    // It must not read as an open window, or the wheel would stop working
    // over the Edit and Mix windows (OverlayWatch.qml).
    readonly property bool notAnOverlay: true
    objectName: "agentWaitingPill"
    visible: controller.view.canApprove && !controller.open
    implicitWidth: waiting.implicitWidth + 3 * Theme.space2 + 72
    implicitHeight: 32
    width: implicitWidth
    height: implicitHeight

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: Theme.raised
        border.color: Theme.caution
        Text {
            id: waiting
            anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            text: "The mix agent waits for your approval"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        SButton {
            objectName: "agentWaitingOpen"
            anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            width: 72
            text: "Review"
            onClicked: pill.controller.toggleOpen()
        }
    }
}
