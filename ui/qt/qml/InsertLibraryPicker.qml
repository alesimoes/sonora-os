// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tone library in an amp or cabinet panel (docs/user/tone-library.md):
// what the slot holds, a search box, and the library's captures or responses.
// A click loads the item; the engine answers and the mark moves. Importing
// is done in Tone Match, Library tab: this list only chooses.
import QtQuick
import Sonora

Column {
    id: picker
    required property var ctl
    readonly property var view: ctl.view
    objectName: "insertLibraryPicker"
    spacing: Theme.space1

    Text {
        objectName: "insertLibraryTitle"
        text: picker.view.title || ""
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Row {
        spacing: Theme.space2
        Text {
            objectName: "insertLibraryCurrent"
            anchors.verticalCenter: parent.verticalCenter
            width: picker.width - noneButton.width - Theme.space2
            elide: Text.ElideMiddle
            text: (picker.view.busy ? "Loading... " : "Loaded: ") + (picker.view.current || "Built-in")
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            id: noneButton
            objectName: "insertLibraryNone"
            width: 64
            // Back to the capture or response built into the plug-in, which is
            // what an empty slot plays (ui_tone_match slot_picker.h, kBuiltIn).
            text: "Built-in"
            available: picker.view.current !== "Built-in" && !picker.view.busy
            onClicked: if (available) picker.ctl.clear()
        }
    }
    Rectangle {
        width: picker.width
        height: 24
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: search.activeFocus ? Theme.accent : Theme.borderSubtle
        TextInput {
            id: search
            objectName: "insertLibrarySearch"
            anchors.fill: parent
            anchors.leftMargin: Theme.space1
            anchors.rightMargin: Theme.space1
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            onTextChanged: picker.ctl.query = text
        }
        Text {
            anchors.fill: search
            verticalAlignment: Text.AlignVCenter
            visible: search.text.length === 0 && !search.activeFocus
            text: "Search by name"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Text {
        objectName: "insertLibraryEmpty"
        visible: text.length > 0
        width: picker.width
        wrapMode: Text.Wrap
        text: picker.view.emptyText || ""
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    ListView {
        id: list
        objectName: "insertLibraryList"
        width: picker.width
        height: Math.min(contentHeight, 168)
        clip: true
        model: picker.view.rows || []
        delegate: Rectangle {
            id: row
            required property var modelData
            objectName: "insertLibraryRow_" + modelData.name
            width: list.width
            height: 34
            radius: Theme.radiusSmall
            color: modelData.current ? Theme.sunken : "transparent"
            border.color: modelData.current ? Theme.accent : "transparent"
            opacity: modelData.present ? 1 : 0.5
            Column {
                anchors.fill: parent
                anchors.leftMargin: Theme.space1
                anchors.rightMargin: Theme.space1
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.modelData.name
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: row.modelData.current ? Font.Bold : Font.Normal }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.modelData.detail + " - " + row.modelData.licence
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textOverline }
                }
            }
            MouseArea {
                anchors.fill: parent
                enabled: row.modelData.present && !picker.view.busy
                onClicked: picker.ctl.choose(row.modelData.sha256)
            }
        }
    }
}
