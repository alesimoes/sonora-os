// SPDX-License-Identifier: GPL-3.0-or-later
//
// How the last bounce ended, in the Bounce window (ADR-0306; docs/design/
// bounce-window.md section 2.8). The words come from the shell
// (BounceOutcome), this draws them. A bounce with dropouts is never drawn in
// the OK colour or called just "Saved": the title says how many and the border
// is the caution colour. The path is always shown in full, selectable, and
// Copy always works: Open folder and Open file ask the desktop, which an
// appliance may not have, and say so when it does not.
import QtQuick
import Sonora

Rectangle {
    id: panel
    required property var owner
    readonly property var shell: owner.shell
    readonly property string kind: shell.bounceResultKind
    readonly property bool flagged: kind === "dropouts" || kind === "stopped" || kind === "failed"
                                    || kind === "unreadable"
    readonly property bool hasFile: kind === "ok" || kind === "dropouts"
    readonly property bool hasFolder: shell.bounceResultFolder.length > 0
    property alias titleItem: title

    width: parent.width
    visible: kind.length > 0
    height: body.implicitHeight + 2 * Theme.space2
    radius: Theme.radius
    color: Theme.sunken
    border.color: flagged ? Theme.caution : Theme.borderSubtle

    // Offline cannot drop out, so it is the way out only when this session can
    // run there (ADR-0305): the window's own rule says whether it can.
    function dropoutHint() {
        if (owner.offlineAllowed) {
            return "Offline does not play in real time, so it cannot drop out this way: try Offline."
        }
        return "Offline is not available here: " + owner.offlineReason
    }

    Column {
        id: body
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
        spacing: Theme.space1

        Text {
            id: title
            objectName: "bounceResult"
            width: parent.width
            wrapMode: Text.Wrap
            text: panel.shell.bounceResultTitle
            color: panel.flagged ? Theme.caution
                 : panel.kind === "cancelled" ? Theme.textSecondary : Theme.input
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
        }
        Text {
            objectName: "bounceMeasure"
            visible: text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: panel.shell.bounceMeasureText
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Text {
            objectName: "bounceShort"
            visible: text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: panel.shell.bounceShortText
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
        Text {
            objectName: "bounceDropoutNote"
            visible: panel.kind === "dropouts"
            width: parent.width
            wrapMode: Text.Wrap
            text: "This file is not a clean bounce."
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Flickable {
            objectName: "bounceDropoutList"
            visible: panel.kind === "dropouts" && panel.shell.bounceDropouts.length > 0
            width: parent.width
            height: Math.min(96, flow.implicitHeight)
            contentWidth: width
            contentHeight: flow.implicitHeight
            clip: true
            Flow {
                id: flow
                width: parent.width
                spacing: Theme.space1
                Repeater {
                    model: panel.shell.bounceDropouts
                    Rectangle {
                        required property var modelData
                        required property int index
                        objectName: "bounceDropoutChip_" + index
                        implicitWidth: Math.max(56, chipText.implicitWidth + 2 * Theme.space2)
                        implicitHeight: 24
                        radius: Theme.radiusSmall
                        color: Theme.raised
                        border.color: Theme.caution
                        Text {
                            id: chipText
                            anchors.centerIn: parent
                            text: parent.modelData.text
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                        }
                    }
                }
            }
        }
        Text {
            objectName: "bounceDropoutListNote"
            visible: text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: panel.shell.bounceDropoutNote
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            objectName: "bounceDropoutHint"
            visible: panel.kind === "dropouts"
            width: parent.width
            wrapMode: Text.Wrap
            text: panel.dropoutHint()
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        // The old engine's relative line: all we know of where it went.
        Text {
            objectName: "bounceRelativePath"
            visible: panel.kind === "relative"
            width: parent.width
            wrapMode: Text.WrapAnywhere
            text: panel.shell.bounceResult
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        TextInput {
            id: pathText
            objectName: "bounceResultPath"
            visible: panel.shell.bounceResultPath.length > 0
            width: parent.width
            readOnly: true
            selectByMouse: true
            wrapMode: TextInput.WrapAnywhere
            text: panel.shell.bounceResultPath
            color: Theme.textSecondary
            selectionColor: Theme.selectionFill
            selectedTextColor: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Flow {
            width: parent.width
            spacing: Theme.space2
            visible: panel.kind === "dropouts" || panel.kind === "stopped" || panel.kind === "failed"
                     || panel.kind === "unreadable" || panel.hasFile || panel.kind === "stems"
            SButton {
                objectName: "bounceAgain"
                visible: panel.shell.bounceCanAgain
                text: "Bounce again"; implicitWidth: 104
                available: panel.shell.bounceAvailable && !panel.shell.bounceRunning
                onClicked: panel.shell.bounceAgain()
            }
            SButton {
                objectName: "bounceCopyPath"
                visible: pathText.visible
                text: panel.shell.bounceCopied ? "Copied" : "Copy path"; implicitWidth: 96
                onClicked: panel.shell.copyToClipboard(panel.shell.bounceResultPath)
            }
            SButton {
                objectName: "bounceOpenFolder"
                visible: panel.hasFolder
                text: "Open folder"; implicitWidth: 104
                onClicked: panel.shell.revealPath(panel.shell.bounceResultFolder)
            }
            SButton {
                objectName: "bounceOpenFile"
                visible: panel.hasFile && pathText.visible
                text: "Open file"; implicitWidth: 112
                onClicked: panel.shell.revealFile(panel.shell.bounceResultPath)
            }
        }
        // What Open or Copy had to say; held until the next action.
        Text {
            objectName: "bounceOpenNote"
            visible: text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: panel.shell.bounceOpenNote
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
