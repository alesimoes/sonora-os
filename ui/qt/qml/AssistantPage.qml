// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings > Assistant (docs/design/mix-assistant-window.md section 8): the
// switch for the optional Claude layer, off until the operator turns it on;
// the model name; and the sheet "What is sent", which shows the request body
// the session would produce. Sonora holds no API key (ADR-0332).
import QtQuick
import Sonora

Column {
    id: page
    required property QtObject assistant
    required property ShellModel shell
    // The state of the operator's Claude Code; null where the build gave none.
    property QtObject claude: typeof claudeStatus !== "undefined" ? claudeStatus : null
    spacing: Theme.space2

    Component.onCompleted: if (visible && claude) claude.ensureChecked()
    onVisibleChanged: {
        if (visible) {
            assistant.reset()
            if (claude) claude.ensureChecked()
        }
    }

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }
    component Caption: Text {
        width: page.width
        wrapMode: Text.Wrap
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    // A single-line field; keys go to it, not to the profile, while it has focus.
    component Field: Rectangle {
        id: field
        property alias input: textInput
        property alias text: textInput.text
        property string placeholder
        signal accepted()
        signal cancelled()
        width: 260; height: 24
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: textInput.activeFocus ? Theme.accent : Theme.borderSubtle
        TextInput {
            id: textInput
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.text
            selectionColor: Theme.selectionFill
            selectedTextColor: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            onActiveFocusChanged: page.shell.setTextEntry(activeFocus)
            Keys.onReturnPressed: field.accepted()
            Keys.onEnterPressed: field.accepted()
            Keys.onEscapePressed: field.cancelled()
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: textInput.text.length === 0 && !textInput.activeFocus
                text: field.placeholder
                color: Theme.textTertiary
                font: textInput.font
            }
        }
    }

    // --- the switch ---
    Item {
        width: parent.width
        height: 22
        Overline { anchors.verticalCenter: parent.verticalCenter; text: "USE CLAUDE" }
        Rectangle {
            id: toggle
            objectName: "assistantSwitch"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: 40; height: 22
            radius: 11
            color: page.assistant.enabled ? Theme.accent : Theme.raised
            border.color: Theme.borderStrong
            Rectangle {
                width: 16; height: 16; radius: 8
                y: 3
                x: page.assistant.enabled ? parent.width - width - 3 : 3
                color: page.assistant.enabled ? Theme.textOnAccent : Theme.text
            }
            MouseArea {
                anchors.fill: parent
                onClicked: page.assistant.enabled = !page.assistant.enabled
            }
        }
    }
    Caption { objectName: "assistantSwitchLabel"; text: page.assistant.switchLabel }
    Caption {
        objectName: "assistantOffLine"
        visible: text.length > 0
        text: page.assistant.offLine
        color: Theme.textTertiary
    }

    // --- your Claude Code: state and Re-check (ADR-0332) ---
    Overline { text: "CLAUDE CODE" }
    Row {
        spacing: Theme.space2
        visible: page.claude !== null
        Rectangle {
            width: 260; height: 24
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.borderSubtle
            Text {
                objectName: "claudeStateText"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                text: page.claude ? page.claude.stateText : ""
                color: page.claude && page.claude.available ? Theme.text : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
        SButton {
            objectName: "claudeRecheck"
            text: "Re-check"
            implicitWidth: 72; implicitHeight: 24
            available: page.claude !== null && !page.claude.checking
            onClicked: page.claude.recheck()
        }
    }
    Caption {
        objectName: "claudeHelpText"
        visible: page.claude !== null
        text: page.claude ? page.claude.helpText : ""
        color: Theme.textTertiary
    }

    // --- the model ---
    Overline { text: "MODEL" }
    Field {
        id: modelInput
        objectName: "assistantModelInput"
        text: page.assistant.modelName
        onAccepted: page.assistant.modelName = text
        onCancelled: text = page.assistant.modelName
    }
    Caption {
        objectName: "assistantModelRefusal"
        visible: text.length > 0
        text: page.assistant.modelRefusal
        color: Theme.alarm
    }

    SButton {
        objectName: "assistantSentButton"
        text: "What is sent"
        implicitWidth: 120; implicitHeight: 24
        onClicked: page.assistant.showSent()
    }

    // --- the sheet: the exact body ---
    Rectangle {
        objectName: "assistantSheet"
        visible: page.assistant.sheetOpen
        width: page.width
        height: sheetColumn.implicitHeight + 2 * Theme.space2
        radius: Theme.radius
        color: Theme.window
        border.color: Theme.borderStrong
        Column {
            id: sheetColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
            spacing: Theme.space1
            Item {
                width: parent.width
                height: 22
                Overline { anchors.verticalCenter: parent.verticalCenter; text: "WHAT IS SENT" }
                SButton {
                    objectName: "assistantSheetClose"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    text: "×"; implicitWidth: 22; implicitHeight: 20; fontPx: Theme.textBody
                    onClicked: page.assistant.closeSent()
                }
            }
            Text {
                objectName: "assistantSheetSize"
                width: parent.width
                wrapMode: Text.Wrap
                text: page.assistant.sheetBusy ? "Asking the engine..."
                      : page.assistant.sheetSize
                color: page.assistant.sheetOverCap ? Theme.caution : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                objectName: "assistantSheetError"
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.Wrap
                text: page.assistant.sheetError
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Rectangle {
                width: parent.width
                height: 200
                visible: page.assistant.sheetBody.length > 0
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.borderSubtle
                Flickable {
                    id: bodyScroll
                    anchors { fill: parent; margins: Theme.space1 }
                    clip: true
                    contentWidth: bodyText.implicitWidth
                    contentHeight: bodyText.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    Text {
                        id: bodyText
                        objectName: "assistantSheetBody"
                        text: page.assistant.sheetBody
                        wrapMode: Text.NoWrap
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    WheelHandler {
                        onWheel: (e) => bodyScroll.contentY = Math.max(0, Math.min(
                            bodyScroll.contentHeight - bodyScroll.height, bodyScroll.contentY - e.angleDelta.y / 4))
                    }
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "It travels inside a fixed instruction that names the model."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "Not sent: audio, plug-in parameter values, file paths."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }
}
