// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the session names and does not hold (docs/user/tone-library.md): amp
// captures and cabinet responses whose file is not in the session folder.
// The session is open; the affected plug-ins pass their signal through. Each
// item offers the tone library's copy when the library has the same file,
// and Locate for a file on disk, which is taken only when it is the same
// file. Later closes the dialog and leaves everything as it is.
import QtQuick
import QtQuick.Dialogs
import Sonora

Item {
    id: dialog
    required property var model
    objectName: "missingModelsDialog"
    anchors.fill: parent
    visible: model.open

    property int locateIndex: -1
    property bool locateImport: false

    Rectangle {
        anchors.fill: parent
        color: "#000000"
        opacity: 0.45
        MouseArea { anchors.fill: parent }  // the dialog is modal: clicks do not reach the session
    }
    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 720)
        height: Math.min(parent.height - 2 * Theme.space4, body.implicitHeight + 2 * Theme.space3)
        radius: Theme.radiusSmall
        color: Theme.raised
        border.color: Theme.borderSubtle
        Column {
            id: body
            anchors.fill: parent
            anchors.margins: Theme.space3
            spacing: Theme.space2
            Text {
                objectName: "missingModelsTitle"
                text: dialog.model.count === 1 ? "1 capture or response is missing"
                                               : dialog.model.count + " captures or responses are missing"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.Bold }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "The session is open. These plug-ins pass their signal through unchanged until their file is back. "
                      + "A file is taken only when it is exactly the one the session used."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            ListView {
                id: list
                objectName: "missingModelsList"
                width: parent.width
                height: Math.min(contentHeight, 320)
                clip: true
                spacing: Theme.space1
                model: dialog.model.items
                delegate: Rectangle {
                    id: item
                    required property var modelData
                    objectName: "missingModelsItem_" + modelData.index
                    width: list.width
                    height: itemBody.implicitHeight + 2 * Theme.space1
                    radius: Theme.radiusSmall
                    color: Theme.sunken
                    Column {
                        id: itemBody
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: Theme.space1
                        spacing: Theme.space1
                        Text {
                            width: parent.width
                            elide: Text.ElideMiddle
                            text: (item.modelData.kind === "nam" ? "Amp capture" : "Cabinet response") + " on "
                                  + (item.modelData.track || "a track") + ", " + (item.modelData.plugin || "plug-in")
                                  + ": " + item.modelData.file + " (" + item.modelData.problem + ")"
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                        Text {
                            objectName: "missingModelsNote_" + item.modelData.index
                            visible: text.length > 0
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: item.modelData.busy ? "Loading..." : item.modelData.note
                            color: Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                        Row {
                            spacing: Theme.space2
                            SButton {
                                objectName: "missingModelsLibrary_" + item.modelData.index
                                visible: item.modelData.inLibrary
                                width: 200
                                text: "Use \"" + item.modelData.libraryName + "\" from the library"
                                available: !item.modelData.busy
                                onClicked: if (available) dialog.model.useLibrary(item.modelData.index)
                            }
                            SButton {
                                objectName: "missingModelsLocate_" + item.modelData.index
                                width: 88
                                text: "Locate..."
                                available: !item.modelData.busy
                                onClicked: if (available) { dialog.locateIndex = item.modelData.index; dialog.locateImport = false; fileDialog.open() }
                            }
                            SButton {
                                objectName: "missingModelsImport_" + item.modelData.index
                                width: 168
                                text: "Locate and add to library..."
                                available: !item.modelData.busy
                                onClicked: if (available) { dialog.locateIndex = item.modelData.index; dialog.locateImport = true; fileDialog.open() }
                            }
                        }
                    }
                }
            }
            Row {
                spacing: Theme.space2
                SButton {
                    objectName: "missingModelsLater"
                    width: 88
                    text: "Later"
                    onClicked: dialog.model.dismiss()
                }
            }
        }
    }
    FileDialog {
        id: fileDialog
        title: "Locate the file the session used"
        nameFilters: ["Captures and responses (*.nam *.wav)", "All files (*)"]
        onAccepted: dialog.model.locate(dialog.locateIndex, selectedFile.toString(), dialog.locateImport)
    }
}
