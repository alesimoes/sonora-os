// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Agent panel (ai.agent_protocol U1; ADR-0337/0338/0341): what the
// agent is doing and what the operator may say about it. A status line, the
// mode and profile chooser (Full is shown only where the engine granted it),
// the Review diff with Approve and Reject, the held notice (recording hold,
// refusals), a red Stop and the audit trail. It draws what AgentPanelController
// reports and keeps no state of its own beyond what is open.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var ag: controller
    readonly property var v: ag.view
    objectName: "agentWindow"
    visible: ag.open
    anchors.fill: parent
    z: 12

    MouseArea { anchors.fill: parent }

    component Label: Text {
        color: Theme.textSecondary
        wrapMode: Text.Wrap
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Rectangle {
        id: sheet
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 640)
        height: Math.min(parent.height - 2 * Theme.space4, 720)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Item {
            id: header
            x: Theme.space3
            width: parent.width - 2 * Theme.space3
            height: 36
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Mix Agent"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            SButton {
                objectName: "agentClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 24
                text: "x"
                onClicked: win.ag.toggleOpen()
            }
        }

        Column {
            id: body
            x: Theme.space3
            y: header.height
            width: parent.width - 2 * Theme.space3
            spacing: Theme.space2

            Rectangle {
                width: parent.width
                height: statusText.implicitHeight + 2 * Theme.space2
                radius: Theme.radiusSmall
                color: Theme.sunken
                Text {
                    id: statusText
                    objectName: "agentStatus"
                    x: Theme.space2; y: Theme.space2
                    width: parent.width - 2 * Theme.space2
                    wrapMode: Text.Wrap
                    text: win.v.status
                    color: win.v.connected ? Theme.text : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
            }

            Row {
                spacing: Theme.space1
                Label { text: "When it finishes"; width: 110; anchors.verticalCenter: parent.verticalCenter }
                SButton {
                    objectName: "agentAuto"
                    text: "Apply automatically"
                    active: !win.v.reviewChosen
                    available: win.v.choosersEnabled
                    onClicked: win.ag.setReview(false)
                }
                SButton {
                    objectName: "agentReview"
                    text: "Review first"
                    active: win.v.reviewChosen
                    available: win.v.choosersEnabled
                    onClicked: win.ag.setReview(true)
                }
            }
            Row {
                spacing: Theme.space1
                Label { text: "What it may do"; width: 110; anchors.verticalCenter: parent.verticalCenter }
                SButton {
                    objectName: "agentCareful"
                    text: "Careful"
                    active: !win.v.fullChosen
                    available: win.v.choosersEnabled
                    onClicked: win.ag.requestProfile("careful")
                }
                // Not drawn at all unless the engine granted it: a button that
                // refuses when pressed would be a control that lies.
                SButton {
                    objectName: "agentFull"
                    visible: win.v.fullSelectable
                    text: "Full"
                    active: win.v.fullChosen
                    available: win.v.choosersEnabled
                    onClicked: win.ag.requestProfile("full")
                }
            }
            Label {
                objectName: "agentProfileNote"
                width: parent.width
                text: win.v.profileNote
            }

            Rectangle {
                objectName: "agentNotice"
                visible: win.v.notice !== ""
                width: parent.width
                height: noticeText.implicitHeight + 2 * Theme.space2
                radius: Theme.radiusSmall
                color: Theme.raised
                border.color: Theme.caution
                Text {
                    id: noticeText
                    x: Theme.space2; y: Theme.space2
                    width: parent.width - 4 * Theme.space2 - 60
                    wrapMode: Text.Wrap
                    text: win.v.notice
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                SButton {
                    objectName: "agentNoticeDismiss"
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    width: 52
                    text: "Dismiss"
                    onClicked: win.ag.dismissNotice()
                }
            }
            Label {
                objectName: "agentResult"
                visible: win.v.result !== ""
                width: parent.width
                text: win.v.result
                color: Theme.text
            }

            // Review: what the agent wants to change, and the operator's say.
            Rectangle {
                objectName: "agentReviewBox"
                visible: win.v.canApprove
                width: parent.width
                height: Math.min(220, reviewColumn.implicitHeight + 2 * Theme.space2)
                radius: Theme.radiusSmall
                color: Theme.sunken
                clip: true
                Flickable {
                    anchors { fill: parent; margins: Theme.space2 }
                    contentHeight: reviewColumn.implicitHeight
                    Column {
                        id: reviewColumn
                        width: parent.width
                        spacing: 2
                        Label { text: "The agent wants to make these changes"; color: Theme.text; width: parent.width }
                        Repeater {
                            model: win.v.diff
                            Label { objectName: "agentDiff" + index; text: modelData; width: reviewColumn.width }
                        }
                        Label {
                            objectName: "agentDestructive"
                            visible: win.v.destructiveText !== ""
                            width: parent.width
                            text: win.v.destructive.join("\n") + "\n" + win.v.destructiveText
                            color: Theme.caution
                        }
                    }
                }
            }
            Row {
                visible: win.v.canApprove
                spacing: Theme.space1
                SButton {
                    objectName: "agentApprove"
                    text: win.v.approveLabel
                    onClicked: win.ag.approve(false)
                }
                SButton {
                    objectName: "agentConfirm"
                    visible: win.v.needsConfirm
                    text: "Yes, approve them"
                    onClicked: win.ag.approve(true)
                }
                SButton {
                    objectName: "agentReject"
                    text: "Reject and discard"
                    onClicked: win.ag.reject()
                }
            }

            SButton {
                objectName: "agentStop"
                visible: win.v.canStop
                width: 200
                text: "Stop and discard"
                active: true
                activeColour: Theme.alarm
                onClicked: win.ag.stop()
            }

            Label { text: "What the agent did (" + win.v.audit.length + ")"; color: Theme.text }
        }

        ListView {
            id: trail
            objectName: "agentAudit"
            x: Theme.space3
            y: body.y + body.height + Theme.space1
            width: parent.width - 2 * Theme.space3
            height: sheet.height - y - Theme.space3
            clip: true
            model: win.v.audit
            onCountChanged: positionViewAtEnd()
            delegate: Label {
                width: trail.width
                text: modelData.verdict + "  " + modelData.tool +
                      (modelData.reason !== "" ? " - " + modelData.reason : "") +
                      (modelData.text !== "" ? "  (" + modelData.text + ")" : "")
                color: modelData.refused ? Theme.caution : Theme.textSecondary
            }
        }
    }
}
