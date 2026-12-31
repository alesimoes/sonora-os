// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Import > Session...: a Pro Tools, AAF, OMF or MIDI file opened as a
// new Sonora session. The file is chosen in the system's own dialog (through
// the desktop portal) the way every other application does it, remembering
// the last folder. Under the kiosk, or with no portal, the panel draws a
// simple browser instead: places on the left, the folder's importable files
// on the right, a reader this build lacks listed with the library it needs.
// Either way a compact sheet follows: source, format, the new session's name
// (editable) and location, Import / Cancel, then progress and what came
// across and what was dropped, which the operator reads before trusting the
// session.
//
// A refusal is held in the alarm colour until dismissed.
import QtQuick
import QtQuick.Dialogs
import Sonora

Item {
    id: panel
    required property var session
    readonly property var model: session.foreignImporter()
    objectName: "foreignImportPanel"
    visible: false
    anchors.fill: parent
    z: 10

    // The browser we draw: only without the system dialog, and until a file is chosen.
    readonly property bool browsing: !model.nativeDialog && model.source.length === 0 && !model.done
    readonly property bool sheet: !browsing

    function show() {
        model.show()
        visible = true
        pick()
    }
    function pick() {
        if (!model.nativeDialog) return
        nativeDialog.currentFolder = model.startFolder
        nativeDialog.open()
    }
    function change() {
        model.clearSource()
        pick()
    }
    function close() {
        if (model.busy) return
        visible = false
    }

    // A clean success is information, not a state to leave standing: the
    // sheet puts itself away once the session is open. A report that names
    // dropped or approximated things stays until Close, and a refusal stays
    // until dismissed.
    readonly property bool cleanSuccess: model.opened && model.refusal.length === 0
                                         && model.report.length === 1
                                         && model.report[0].indexOf("Nothing") === 0
    Timer {
        objectName: "foreignAutoClose"
        interval: 4000
        running: panel.visible && panel.cleanSuccess
        onTriggered: panel.close()
    }

    FileDialog {
        id: nativeDialog
        objectName: "foreignNativeDialog"
        title: "Import Session"
        fileMode: FileDialog.OpenFile
        nameFilters: panel.model.nameFilters
        onAccepted: panel.model.chooseUrl(selectedFile)
        // Nothing chosen and nothing to show: the panel has no reason to stay.
        onRejected: if (panel.model.source.length === 0) panel.close()
    }

    MouseArea {
        anchors.fill: parent
        onClicked: if (!panel.sheet) panel.close()
    }

    Rectangle {
        anchors.centerIn: parent
        visible: panel.browsing
        objectName: "foreignBrowser"
        width: 780
        height: 400
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Column {
            anchors { fill: parent; margins: Theme.space4 }
            spacing: Theme.space2

            Text {
                text: "Import Session"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                width: parent.width
                spacing: Theme.space2
                SButton {
                    objectName: "foreignUp"
                    text: "Up"
                    implicitHeight: 24
                    available: !panel.model.busy
                    onClicked: panel.model.up()
                }
                Text {
                    width: parent.width - 60
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideMiddle
                    text: panel.model.folder
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }

            Row {
                width: parent.width
                height: 190
                spacing: Theme.space3

                Column {
                    width: 140
                    spacing: 2
                    Repeater {
                        model: panel.model.places
                        SButton {
                            required property var modelData
                            objectName: "foreignPlace"
                            width: 140
                            alignLeft: true
                            bold: false
                            text: modelData.name
                            available: !panel.model.busy
                            onClicked: panel.model.open(modelData.path)
                        }
                    }
                }

                Rectangle {
                    width: parent.width - 140 - Theme.space3
                    height: parent.height
                    radius: Theme.radiusSmall
                    color: Theme.sunken
                    clip: true
                    ListView {
                        id: list
                        objectName: "foreignList"
                        anchors { fill: parent; margins: 2 }
                        model: panel.model.entries
                        spacing: 2
                        boundsBehavior: Flickable.StopAtBounds
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            objectName: "foreignRow"
                            readonly property bool picked: !modelData.dir && modelData.path === panel.model.source
                            width: list.width
                            height: 36
                            radius: Theme.radiusSmall
                            color: picked ? Theme.selectionFill : area.containsMouse ? Theme.hover : "transparent"
                            border.color: picked ? Theme.accent : "transparent"
                            MouseArea {
                                id: area
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: !panel.model.busy
                                onClicked: {
                                    if (row.modelData.dir) panel.model.open(row.modelData.path)
                                    else panel.model.choose(row.modelData.path)
                                }
                            }
                            Column {
                                anchors { left: parent.left; leftMargin: Theme.space3; right: parent.right
                                          rightMargin: Theme.space3; verticalCenter: parent.verticalCenter }
                                spacing: 1
                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: (row.modelData.dir ? "> " : "") + row.modelData.name
                                    color: row.modelData.usable ? Theme.text : Theme.textTertiary
                                    font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                                }
                                Text {
                                    visible: !row.modelData.dir
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: row.modelData.detail
                                    color: row.modelData.usable ? Theme.textSecondary : Theme.caution
                                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                                }
                            }
                        }
                    }
                    Text {
                        visible: panel.model.entries.length === 0
                        anchors.centerIn: parent
                        text: "No folders or session files here."
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                }
            }

            // Every format, so a reader this build lacks is said before a file is chosen.
            Column {
                objectName: "foreignFormats"
                width: parent.width
                spacing: 1
                Repeater {
                    model: panel.model.formats
                    Text {
                        required property var modelData
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: modelData.available ? modelData.label + " (" + modelData.extension + ")"
                                                  : modelData.note
                        color: modelData.available ? Theme.textSecondary : Theme.caution
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
            }

            Row {
                width: parent.width
                SButton {
                    objectName: "foreignBrowserClose"
                    text: "Cancel"
                    onClicked: panel.close()
                }
            }
        }
    }

    Rectangle {
        visible: panel.sheet
        objectName: "foreignSheet"
        anchors.centerIn: parent
        width: 620
        height: sheetColumn.implicitHeight + 2 * Theme.space4
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Column {
            id: sheetColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
            spacing: Theme.space2

            Text {
                text: "Import Session"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Repeater {
                model: [["Source", panel.model.source, "foreignSource"],
                        ["Format", panel.model.sourceFormat, "foreignFormat"]]
                Row {
                    required property var modelData
                    width: sheetColumn.width
                    spacing: Theme.space2
                    Text {
                        width: 90
                        text: modelData[0]
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    Text {
                        objectName: modelData[2]
                        width: parent.width - 90 - Theme.space2
                        elide: Text.ElideMiddle
                        text: modelData[1]
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                }
            }
            Row {
                width: parent.width
                spacing: Theme.space2
                Text {
                    width: 90
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Name"
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Rectangle {
                    width: parent.width - 90 - Theme.space2
                    height: 26
                    radius: Theme.radiusSmall
                    color: Theme.sunken
                    border.color: panel.model.nameProblem.length > 0 && panel.model.source.length > 0
                                  ? Theme.alarm : Theme.borderSubtle
                    TextInput {
                        objectName: "foreignName"
                        anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        readOnly: panel.model.busy
                        text: panel.model.name
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                        onTextEdited: panel.model.name = text
                    }
                }
            }
            Text {
                objectName: "foreignDestination"
                leftPadding: 90 + Theme.space2
                width: parent.width
                elide: Text.ElideMiddle
                text: panel.model.nameProblem.length > 0 && panel.model.source.length > 0
                      ? panel.model.nameProblem : panel.model.destination
                color: panel.model.nameProblem.length > 0 && panel.model.source.length > 0
                       ? Theme.alarm : Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }

            Rectangle {
                visible: panel.model.refusal.length > 0
                objectName: "foreignRefusal"
                width: parent.width
                height: refusalText.implicitHeight + 2 * Theme.space2
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.alarm
                Text {
                    id: refusalText
                    anchors { left: parent.left; right: dismiss.left; verticalCenter: parent.verticalCenter
                              margins: Theme.space2 }
                    wrapMode: Text.Wrap
                    text: panel.model.refusal
                    color: Theme.alarm
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                SButton {
                    id: dismiss
                    objectName: "foreignDismiss"
                    anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                    text: "Dismiss"
                    onClicked: panel.model.dismissRefusal()
                }
            }

            // Audio files the session names that are not on disk: the import
            // waits for Skip (the rest comes across, these are reported) or Stop.
            Rectangle {
                visible: panel.model.awaitingDecision
                objectName: "foreignMissing"
                width: parent.width
                height: missingCol.implicitHeight + 2 * Theme.space2
                radius: Theme.radiusSmall
                color: Theme.sunken
                border.color: Theme.caution
                Column {
                    id: missingCol
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space2 }
                    spacing: Theme.space1
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "These audio files were not found, beside the session, in its Audio Files folder or anywhere below it:"
                        color: Theme.caution
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                    }
                    // A session can name hundreds: the names scroll, Skip and
                    // Stop stay under them.
                    ListView {
                        objectName: "foreignMissingList"
                        width: parent.width
                        height: Math.min(contentHeight, 160)
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: panel.model.missingMedia
                        delegate: Text {
                            required property string modelData
                            width: ListView.view.width
                            elide: Text.ElideMiddle
                            text: modelData
                            color: Theme.text
                            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                        }
                    }
                    Row {
                        spacing: Theme.space2
                        SButton {
                            objectName: "foreignSkip"
                            text: "Skip"
                            active: true
                            onClicked: panel.model.skipMissing()
                        }
                        SButton {
                            objectName: "foreignStop"
                            text: "Stop"
                            onClicked: panel.model.stopImport()
                        }
                    }
                }
            }

            Rectangle {
                visible: panel.model.busy
                objectName: "foreignProgress"
                width: parent.width
                height: 18
                radius: Theme.radiusSmall
                color: Theme.sunken
                Rectangle {
                    width: panel.model.progress < 0 ? parent.width * 0.15 : parent.width * panel.model.progress / 100
                    height: parent.height
                    radius: Theme.radiusSmall
                    color: Theme.accent
                }
                Text {
                    anchors.centerIn: parent
                    text: panel.model.stage
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }

            // What came across, and what did not.
            Column {
                visible: panel.model.done
                objectName: "foreignResult"
                width: parent.width
                spacing: 2
                Text {
                    width: parent.width
                    text: (panel.model.opened ? "Opened: " : "Converted: ") + panel.model.summary
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
                }
                ListView {
                    objectName: "foreignReport"
                    width: parent.width
                    height: 84
                    clip: true
                    model: panel.model.report
                    delegate: Text {
                        required property string modelData
                        width: ListView.view.width
                        elide: Text.ElideRight
                        text: modelData
                        color: modelData.indexOf("Nothing") === 0 ? Theme.textSecondary : Theme.caution
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
            }

            Row {
                width: parent.width
                spacing: Theme.space2
                SButton {
                    objectName: "foreignDiscard"
                    text: panel.model.discard ? "Discard edits: yes" : "Discard edits: no"
                    available: !panel.model.busy
                    onClicked: panel.model.discard = !panel.model.discard
                }
                Item { width: parent.width - 470; height: 1 }
                SButton {
                    objectName: "foreignChange"
                    text: "Change..."
                    available: !panel.model.busy
                    onClicked: panel.change()
                }
                SButton {
                    objectName: "foreignOpen"
                    visible: panel.model.done && !panel.model.opened
                    text: "Open session"
                    onClicked: panel.model.openImported()
                }
                SButton {
                    objectName: "foreignClose"
                    text: panel.model.done ? "Close" : "Cancel"
                    available: !panel.model.busy
                    onClicked: panel.close()
                }
                SButton {
                    objectName: "foreignGo"
                    primary: true
                    text: "Import"
                    active: panel.model.canImport && !panel.model.awaitingDecision
                    available: panel.model.canImport && !panel.model.awaitingDecision
                    onClicked: panel.model.startImport()
                }
            }
        }
    }
}
