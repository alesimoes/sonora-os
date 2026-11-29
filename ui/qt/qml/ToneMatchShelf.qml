// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shared tone library in the Library tab (docs/user/tone-library.md): amp
// captures (.nam) and cabinet responses (.wav) brought from outside, kept
// once per user. Import... takes several files, Import folder... a folder,
// and both can be dropped here; the licence and origin given are written on
// each item's card. A refused file says why and what to do, per file, and
// stays on screen until dismissed. Remove asks first when the session uses
// the item; an item whose file went offers Re-link.
import QtQuick
import QtQuick.Dialogs
import Sonora

Column {
    id: shelf
    required property var ctl
    objectName: "toneShelf"
    spacing: Theme.space2

    property string licence: "unknown"
    property string relinkSha: ""
    readonly property var licences: [
        { key: "own", label: "Own" }, { key: "cc", label: "CC" }, { key: "mit", label: "MIT" },
        { key: "other", label: "Other" }, { key: "unknown", label: "Unknown" }]

    function importAll(urls) {
        var list = []
        for (var i = 0; i < urls.length; ++i) list.push(urls[i].toString())
        shelf.ctl.importUrls(list, shelf.licence, licenceBox.text, originBox.text)
    }

    component Field: Rectangle {
        id: box
        property alias text: field.text
        property string hint
        signal accepted()
        height: 24
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: field.activeFocus ? Theme.accent : Theme.borderSubtle
        TextInput {
            id: field
            anchors { fill: parent; leftMargin: Theme.space1; rightMargin: Theme.space1 }
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            maximumLength: 96
            selectByMouse: true
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            onAccepted: box.accepted()
        }
        Text {
            anchors { fill: parent; leftMargin: Theme.space1 }
            verticalAlignment: Text.AlignVCenter
            visible: field.text.length === 0 && !field.activeFocus
            text: box.hint
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Text {
        text: "IMPORTED CAPTURES AND RESPONSES"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
    }
    Text {
        objectName: "toneShelfHelp"
        width: parent.width
        wrapMode: Text.Wrap
        text: shelf.ctl.available
              ? "Your own .nam captures and .wav cabinet responses, kept once in " + shelf.ctl.folder
                + ". Drop files or a folder here, or use Import. Say what the licence is: it is written on the item."
              : "There is no library folder on this machine: set SONORA_TONE_LIBRARY_DIR to a folder you can write to."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Row {  // what the operator says about the files to come
        spacing: Theme.space1
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "Licence"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Repeater {
            model: shelf.licences
            SButton {
                required property var modelData
                objectName: "toneShelfLicence_" + modelData.key
                width: 64
                text: modelData.label
                active: shelf.licence === modelData.key
                onClicked: shelf.licence = modelData.key
            }
        }
    }
    Row {
        spacing: Theme.space2
        Field { id: licenceBox; objectName: "toneShelfLicenceText"; width: 220; hint: "Licence note, e.g. CC BY 4.0" }
        Field { id: originBox; objectName: "toneShelfOrigin"; width: 320; hint: "Where it came from (a name or a URL)" }
    }

    Row {
        spacing: Theme.space2
        SButton {
            objectName: "toneShelfImport"
            width: 88
            text: "Import..."
            available: shelf.ctl.available
            onClicked: if (available) fileDialog.open()
        }
        SButton {
            objectName: "toneShelfImportFolder"
            width: 120
            text: "Import folder..."
            available: shelf.ctl.available
            onClicked: if (available) folderDialog.open()
        }
        Field {
            id: searchBox
            objectName: "toneShelfSearch"
            width: 240
            hint: "Search by name"
            onTextChanged: shelf.ctl.query = text
        }
    }

    Rectangle {  // the drop target
        objectName: "toneShelfDrop"
        width: parent.width
        height: 40
        radius: Theme.radiusSmall
        color: drop.containsDrag ? Theme.sunken : "transparent"
        border.color: drop.containsDrag ? Theme.accent : Theme.borderSubtle
        Text {
            anchors.centerIn: parent
            text: "Drop .nam and .wav files, or a folder of them, here"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        DropArea {
            id: drop
            anchors.fill: parent
            enabled: shelf.ctl.available
            onDropped: (d) => { if (d.hasUrls && d.urls.length > 0) shelf.importAll(d.urls) }
        }
    }

    // What the last import did, file by file; held until dismissed.
    Column {
        objectName: "toneShelfReport"
        width: parent.width
        spacing: 2
        visible: shelf.ctl.summary.length > 0
        Row {
            spacing: Theme.space2
            Text {
                objectName: "toneShelfSummary"
                anchors.verticalCenter: parent.verticalCenter
                text: shelf.ctl.summary
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
            }
            SButton { objectName: "toneShelfDismiss"; width: 64; text: "Dismiss"; onClicked: shelf.ctl.dismiss() }
        }
        Repeater {
            model: shelf.ctl.lines
            Text {
                required property var modelData
                width: shelf.width
                wrapMode: Text.Wrap
                text: (modelData.file.length > 0 ? modelData.file + ": " : "") + modelData.text
                color: modelData.ok ? Theme.textSecondary : Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }
    Text {
        objectName: "toneShelfNotice"
        visible: shelf.ctl.notice.length > 0
        width: parent.width
        wrapMode: Text.Wrap
        text: shelf.ctl.notice
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Row {  // Remove of an item the session uses: asked first
        objectName: "toneShelfConfirm"
        visible: shelf.ctl.confirm.text !== undefined
        spacing: Theme.space2
        Text {
            width: shelf.width - 180
            wrapMode: Text.Wrap
            text: shelf.ctl.confirm.text ?? ""
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton { objectName: "toneShelfConfirmRemove"; width: 72; text: "Remove"; onClicked: shelf.ctl.confirmRemove() }
        SButton { objectName: "toneShelfKeep"; width: 72; text: "Keep"; onClicked: shelf.ctl.cancelRemove() }
    }

    component ItemRow: Row {
        id: item
        required property var entry
        spacing: Theme.space2
        Field {
            id: nameBox
            objectName: "toneShelfName_" + item.entry.sha256.substring(0, 8)
            width: 180
            text: item.entry.name
            onAccepted: shelf.ctl.rename(item.entry.sha256, text)
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: 250
            elide: Text.ElideRight
            text: item.entry.detail
            color: item.entry.present ? Theme.textSecondary : Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: 130
            elide: Text.ElideRight
            text: item.entry.licence + (item.entry.inUse ? "  IN USE" : "")
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        SButton {
            objectName: "toneShelfRelink_" + item.entry.sha256.substring(0, 8)
            visible: !item.entry.present
            width: 72
            text: "Re-link..."
            onClicked: { shelf.relinkSha = item.entry.sha256; relinkDialog.open() }
        }
        SButton {
            objectName: "toneShelfRemove_" + item.entry.sha256.substring(0, 8)
            width: 64
            text: "Remove"
            onClicked: shelf.ctl.remove(item.entry.sha256)
        }
    }

    Text {
        text: "Amp captures (" + shelf.ctl.captures.length + ")"
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
    }
    Repeater {
        model: shelf.ctl.captures
        ItemRow { required property var modelData; entry: modelData }
    }
    Text {
        text: "Cabinet responses (" + shelf.ctl.responses.length + ")"
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.Bold }
    }
    Repeater {
        model: shelf.ctl.responses
        ItemRow { required property var modelData; entry: modelData }
    }
    Text {
        objectName: "toneShelfEmpty"
        visible: shelf.ctl.captures.length === 0 && shelf.ctl.responses.length === 0
        width: parent.width
        wrapMode: Text.Wrap
        text: shelf.ctl.query.length > 0 ? "Nothing in the library matches the search."
                                         : "Nothing imported yet. Files you import stay on this machine; nothing is uploaded."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    FileDialog {
        id: fileDialog
        objectName: "toneShelfFileDialog"
        title: "Import captures and responses"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["Captures and responses (*.nam *.wav)"]
        onAccepted: shelf.importAll(selectedFiles)
    }
    FolderDialog {
        id: folderDialog
        objectName: "toneShelfFolderDialog"
        title: "Import a folder of captures and responses"
        onAccepted: shelf.importAll([selectedFolder])
    }
    FileDialog {
        id: relinkDialog
        objectName: "toneShelfRelinkDialog"
        title: "Point at the missing file"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Captures and responses (*.nam *.wav)"]
        onAccepted: shelf.ctl.relink(shelf.relinkSha, selectedFile.toString())
    }
}
