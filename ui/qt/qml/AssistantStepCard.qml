// SPDX-License-Identifier: GPL-3.0-or-later
//
// One step of the Mix Assistant's plan (docs/design/mix-assistant-window.md
// sections 2 to 4): a badge naming its source, its title, a checkbox, its
// reason and one diff row per changed value. Read only: a row shows the
// change, the operator edits in the mixer after Apply. The badge is drawn with
// rectangles and text, no mark.
import QtQuick
import Sonora

FocusScope {
    id: card
    // One entry of MixAssistantModel::nativeSteps / claudeSteps.
    required property var step
    property bool locked: false
    signal toggled(bool checked)

    activeFocusOnTab: true
    implicitHeight: body.implicitHeight + 2 * Theme.space2 + 1
    height: implicitHeight
    Keys.onSpacePressed: if (!card.locked) card.toggled(!card.step.checked)
    Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus()
    Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus()

    Rectangle {
        anchors.fill: parent
        color: Theme.panel
        border.color: card.activeFocus ? Theme.accent : "transparent"
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 1
        color: Theme.borderSubtle
    }

    Column {
        id: body
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
        spacing: 2

        Item {
            width: parent.width
            height: 24
            Rectangle {
                id: badge
                objectName: "assistantBadge_" + card.step.key
                anchors.verticalCenter: parent.verticalCenter
                width: 56; height: 16
                radius: Theme.radiusSmall
                color: card.step.source === "Claude" ? Theme.assistantClaudeFill : Theme.raised
                border.color: card.step.source === "Claude" ? Theme.accent : Theme.borderStrong
                Text {
                    anchors.centerIn: parent
                    text: card.step.source
                    color: card.step.source === "Claude" ? Theme.text : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
            Item {
                id: check
                objectName: "assistantCheck_" + card.step.key
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 24; height: 24
                opacity: card.locked ? 0.45 : 1.0
                Rectangle {
                    anchors.centerIn: parent
                    width: 16; height: 16
                    radius: Theme.radiusSmall
                    color: card.step.checked ? Theme.accent : "transparent"
                    border.color: card.step.checked ? Theme.accent : Theme.borderStrong
                    Text {
                        anchors.centerIn: parent
                        visible: card.step.checked
                        text: "✓"
                        color: Theme.textOnAccent
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: !card.locked
                    onClicked: {
                        card.forceActiveFocus()
                        card.toggled(!card.step.checked)
                    }
                }
            }
            Text {
                id: title
                objectName: "assistantTitle_" + card.step.key
                anchors { left: badge.right; leftMargin: Theme.space2; right: check.left; verticalCenter: parent.verticalCenter }
                text: card.step.title
                elide: Text.ElideRight
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                MouseArea { id: titleTip; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
                Tip { text: card.step.title; shown: titleTip.containsMouse && title.truncated }
            }
        }

        Text {
            width: parent.width
            visible: card.step.reason.length > 0
            text: card.step.reason
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            objectName: "assistantNote_" + card.step.key
            width: parent.width
            visible: card.step.note.length > 0
            text: card.step.note
            wrapMode: Text.Wrap
            color: Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }

        Repeater {
            model: card.step.rows
            Item {
                id: row
                required property var modelData
                required property int index
                objectName: "assistantRow_" + card.step.key + "_" + index
                width: body.width
                height: 20
                readonly property int readout: 88
                Text {
                    id: afterText
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    width: row.readout
                    text: row.modelData.after
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                    elide: Text.ElideLeft
                }
                Text {
                    id: arrow
                    anchors { right: afterText.left; verticalCenter: parent.verticalCenter }
                    width: 16
                    horizontalAlignment: Text.AlignHCenter
                    text: "→"
                    color: Theme.textTertiary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    id: beforeText
                    anchors { right: arrow.left; verticalCenter: parent.verticalCenter }
                    width: row.readout
                    horizontalAlignment: Text.AlignRight
                    text: row.modelData.before
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                    elide: Text.ElideLeft
                }
                Text {
                    id: fieldText
                    anchors { right: beforeText.left; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    width: 56
                    text: row.modelData.field
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    elide: Text.ElideRight
                }
                Text {
                    anchors { left: parent.left; right: fieldText.left; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    text: row.modelData.subject
                    color: Theme.text
                    elide: Text.ElideRight
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
        }
    }
}
