// SPDX-License-Identifier: GPL-3.0-or-later
//
// One saved tone or preset of the Library tab (docs/design/tone-match-neural.md
// 5.2, 5.3): an editable name (Enter commits, Escape reverts; the name lives in
// the card, never in the sha256), the mode, the tier badge, the date, the NC
// tag, and Open or Load into session, Rename and Delete. Delete asks first, in
// the row, and never in red: the alarm colour is for banners.
import QtQuick
import Sonora

Rectangle {
    id: row
    required property var tone
    required property var nc
    // "session": Open; "preset": Load into session.
    property string kind: "session"
    property bool editing: false
    property bool confirming: false
    readonly property bool isSession: kind === "session"

    objectName: "toneLibraryRow_" + kind + "_" + tone.sha256.substring(0, 8)
    width: parent ? parent.width : 736
    height: 40
    radius: Theme.radius
    color: Theme.raised
    border.color: Theme.borderSubtle

    function commit() {
        const ok = isSession ? nc.renameTone(tone.sha256, nameField.text) : nc.renamePreset(tone.sha256, nameField.text)
        if (ok) editing = false
    }
    function revert() {
        nameField.text = tone.name
        editing = false
    }

    Row {  // the row's content
        visible: !row.confirming
        anchors { fill: parent; leftMargin: Theme.space1; rightMargin: Theme.space1 }
        spacing: Theme.space2
        Rectangle {
            // The preset row's longer button takes the difference from the name.
            width: row.isSession ? 176 : 112
            height: 24
            anchors.verticalCenter: parent.verticalCenter
            radius: Theme.radiusSmall
            color: row.editing ? Theme.sunken : "transparent"
            border.color: row.editing ? Theme.accent : Theme.borderSubtle
            TextInput {
                id: nameField
                objectName: "toneLibraryName_" + row.kind + "_" + row.tone.sha256.substring(0, 8)
                anchors { fill: parent; leftMargin: Theme.space1; rightMargin: Theme.space1 }
                verticalAlignment: TextInput.AlignVCenter
                readOnly: !row.editing
                clip: true
                maximumLength: 48
                selectByMouse: true
                color: Theme.text
                text: row.tone.name
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                onAccepted: row.commit()
                Keys.onEscapePressed: row.revert()
            }
        }
        Rectangle {
            width: 72
            height: 20
            anchors.verticalCenter: parent.verticalCenter
            radius: 3
            color: "transparent"
            border.color: Theme.borderStrong
            Text {
                anchors.centerIn: parent
                text: row.tone.mode
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
        }
        ToneMatchTierBadge {
            anchors.verticalCenter: parent.verticalCenter
            small: true
            badge: row.tone.badge
        }
        Text {
            width: 88
            anchors.verticalCenter: parent.verticalCenter
            text: row.tone.damaged ? "Damaged" : row.tone.date
            color: row.tone.damaged ? Theme.caution : Theme.textSecondary
            elide: Text.ElideRight
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Rectangle {
            visible: row.tone.nc
            width: 56
            height: 16
            anchors.verticalCenter: parent.verticalCenter
            radius: 3
            color: "transparent"
            border.color: Theme.caution
            Text {
                anchors.centerIn: parent
                text: "NC model"
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
            }
        }
        SButton {
            objectName: "toneLibraryOpen_" + row.kind + "_" + row.tone.sha256.substring(0, 8)
            anchors.verticalCenter: parent.verticalCenter
            width: row.isSession ? 56 : 120
            text: row.isSession ? "Open" : "Load into session"
            available: !row.tone.damaged
            onClicked: if (available) { if (row.isSession) row.nc.openTone(row.tone.sha256); else row.nc.loadPreset(row.tone.sha256) }
        }
        SButton {
            objectName: "toneLibraryRename_" + row.kind + "_" + row.tone.sha256.substring(0, 8)
            anchors.verticalCenter: parent.verticalCenter
            width: 64
            text: "Rename"
            onClicked: { row.editing = true; nameField.forceActiveFocus(); nameField.selectAll() }
        }
        SButton {
            objectName: "toneLibraryDelete_" + row.kind + "_" + row.tone.sha256.substring(0, 8)
            anchors.verticalCenter: parent.verticalCenter
            width: 64
            text: "Delete"
            onClicked: row.confirming = true
        }
    }

    Row {  // the confirmation, in the row
        visible: row.confirming
        anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
        spacing: Theme.space2
        Text {
            objectName: "toneLibraryConfirmText"
            width: parent.width - 160
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: row.isSession ? row.nc.library.deleteText
                                : "Delete this preset? Sessions that loaded it keep their own copy."
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Rectangle {  // Delete: raised, with a record-coloured outline and no red surface
            width: 72
            height: 28
            anchors.verticalCenter: parent.verticalCenter
            radius: Theme.radius
            color: Theme.raised
            border.color: Theme.record
            Text {
                anchors.centerIn: parent
                text: "Delete"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
            }
            MouseArea {
                objectName: "toneLibraryConfirmDelete"
                anchors.fill: parent
                onClicked: {
                    row.confirming = false
                    if (row.isSession) row.nc.deleteTone(row.tone.sha256)
                    else row.nc.deletePreset(row.tone.sha256)
                }
            }
        }
        SButton {
            objectName: "toneLibraryKeep"
            anchors.verticalCenter: parent.verticalCenter
            width: 72
            height: 28
            text: "Keep"
            onClicked: row.confirming = false
        }
    }
}
