// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference songs of the Reference view (ADR-0419): add by path or with
// the file dialog, switch each on or off, remove it. A refused file says why.
import QtQuick
import QtQuick.Dialogs
import Sonora
import ".."

Item {
    id: list
    required property QtObject refs
    readonly property var rows: refs.references
    readonly property bool full: rows.length >= refs.maxReferences

    function submitPath() {
        const p = pathField.text.trim()
        if (p.length > 0 && refs.add(p)) pathField.text = ""
    }

    Text {
        id: title
        text: "REFERENCES  " + list.rows.length + "/" + list.refs.maxReferences
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    // Typing a path stays for the appliance, which has no file manager.
    Rectangle {
        id: field
        anchors { left: parent.left; right: parent.right; top: title.bottom; topMargin: Theme.space1 }
        height: 26
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: pathField.activeFocus ? Theme.accent : Theme.borderSubtle
        TextInput {
            id: pathField
            objectName: "balancePathField"
            anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            clip: true
            selectByMouse: true
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            onAccepted: list.submitPath()
            Text {
                visible: pathField.text.length === 0
                anchors.verticalCenter: parent.verticalCenter
                text: "Path, then Enter"
                color: Theme.textTertiary
                font: pathField.font
            }
        }
    }
    // The view's primary action: filled green (Theme.brand) once SButton has
    // its `primary` property (another branch): set `primary: true` here.
    SButton {
        id: browse
        objectName: "balanceBrowse"
        anchors { left: parent.left; right: parent.right; top: field.bottom; topMargin: Theme.space1 }
        height: 26
        text: "Add reference..."
        available: !list.full
        onClicked: if (available) dialog.open()
    }
    FileDialog {
        id: dialog
        title: "Reference audio"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["Audio (*.wav *.bwf *.mp3)", "All files (*)"]
        onAccepted: {
            for (let i = 0; i < selectedFiles.length; ++i) list.refs.add(selectedFiles[i].toString())
        }
    }
    ListView {
        objectName: "balanceReferenceRows"
        anchors { left: parent.left; right: parent.right; top: browse.bottom; bottom: parent.bottom
                  topMargin: Theme.space2 }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: list.rows
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            width: ListView.view.width
            height: 36
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 16; height: 16; radius: 3
                color: row.modelData.enabled ? Theme.accent : "transparent"
                border.color: row.modelData.enabled ? Theme.accent : Theme.borderStrong
                MouseArea {
                    anchors { fill: parent; margins: -4 }
                    onClicked: list.refs.setEnabled(row.index, !row.modelData.enabled)
                }
            }
            Column {
                anchors { left: parent.left; leftMargin: 22; right: remove.left; rightMargin: Theme.space1
                          verticalCenter: parent.verticalCenter }
                Text {
                    width: parent.width
                    text: row.modelData.name
                    elide: Text.ElideMiddle
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                Text {
                    width: parent.width
                    text: row.modelData.note.length > 0 ? row.modelData.note : row.modelData.length
                    elide: Text.ElideRight
                    color: row.modelData.bad ? Theme.alarm : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
            SButton {
                id: remove
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                implicitWidth: 20; implicitHeight: 20
                text: "×"; bold: false
                onClicked: list.refs.remove(row.index)
            }
        }
    }
}
