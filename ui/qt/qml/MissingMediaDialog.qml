// SPDX-License-Identifier: GPL-3.0-or-later
//
// Missing audio files (ADR-0301): every file the engine cannot open, each
// with Locate... and Skip, and the browser Locate picks the file in (there is
// no desktop file dialog on the appliance). Playback is never refused for a
// missing file; its clips play silence until it is located or comes back.
// Nothing here deletes a source or a clip.
//
// By keyboard: Up/Down choose a file, Return locates it, S skips it, Escape
// closes (or leaves the browser); in the browser Return opens a folder or
// takes the file, Backspace goes up.
import QtQuick
import Sonora

Item {
    id: dlg
    required property QtObject model
    readonly property bool picking: model !== null && model.locating > 0
    objectName: "missingMediaDialog"
    anchors.fill: parent
    // A null model (the engine's list is gone) must not leave an empty,
    // clickable overlay over the whole window: hidden, never a default-visible item.
    visible: model !== null && model.listOpen
    onVisibleChanged: if (visible) list.forceActiveFocus()

    MouseArea { anchors.fill: parent; onClicked: if (dlg.model) dlg.model.listOpen = false }

    Rectangle {
        id: box
        anchors.centerIn: parent
        width: 640
        height: 440
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent }

        Column {
            anchors { fill: parent; margins: Theme.space4 }
            spacing: Theme.space2

            Text {
                objectName: "missingTitle"
                text: dlg.picking ? "Locate " + dlg.model.locatingName : "Missing audio files"
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Text {
                objectName: "missingRefusal"
                width: parent.width
                visible: text.length > 0
                wrapMode: Text.Wrap
                text: dlg.model ? dlg.model.refusal : ""
                color: Theme.alarm
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
            }
            Text {
                width: parent.width
                visible: !dlg.picking
                wrapMode: Text.Wrap
                text: !dlg.model || dlg.model.count === 0 ? "Nothing is missing."
                      : "These files cannot be opened. Their clips play silence; everything else plays as edited."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }

            ListView {
                id: list
                objectName: "missingList"
                width: parent.width
                height: 270
                visible: !dlg.picking
                clip: true
                spacing: Theme.space1
                model: dlg.model ? dlg.model.entries : []
                currentIndex: 0
                keyNavigationEnabled: true
                Keys.onReturnPressed: if (currentItem) dlg.model.beginLocate(currentItem.entry.sourceId)
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_S && currentItem) { dlg.model.skip(currentItem.entry.sourceId); e.accepted = true }
                    else if (e.key === Qt.Key_Escape) { dlg.model.listOpen = false; e.accepted = true }
                }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property var entry: modelData
                    width: ListView.view.width
                    height: rowText.implicitHeight + 2 * Theme.space2
                    radius: Theme.radiusSmall
                    color: ListView.isCurrentItem ? Theme.hover : Theme.raised
                    opacity: modelData.skipped ? 0.6 : 1.0
                    Text {
                        id: rowText
                        anchors { left: parent.left; right: rowButtons.left; top: parent.top; margins: Theme.space2 }
                        wrapMode: Text.Wrap
                        text: row.modelData.text + (row.modelData.skipped ? "  (skipped)" : "")
                        color: Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Row {
                        id: rowButtons
                        anchors { right: parent.right; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                        spacing: Theme.space1
                        SButton {
                            objectName: "missingLocate"
                            text: "Locate..."
                            implicitHeight: 22
                            onClicked: dlg.model.beginLocate(row.modelData.sourceId)
                        }
                        SButton {
                            objectName: "missingSkip"
                            text: "Skip"
                            implicitHeight: 22
                            available: !row.modelData.skipped
                            onClicked: dlg.model.skip(row.modelData.sourceId)
                        }
                    }
                }
            }

            // The browser: folders first, then the WAV files in the folder.
            Row {
                visible: dlg.picking
                width: parent.width
                spacing: Theme.space2
                SButton {
                    objectName: "missingBrowseUp"
                    text: "Up"
                    implicitHeight: 24
                    onClicked: dlg.model.browseUp()
                }
                Text {
                    width: parent.width - 60
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideMiddle
                    text: dlg.model ? dlg.model.browseFolder : ""
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
            ListView {
                id: browser
                objectName: "missingBrowser"
                width: parent.width
                height: 230
                visible: dlg.picking
                clip: true
                model: dlg.model ? dlg.model.browseEntries : []
                currentIndex: 0
                keyNavigationEnabled: true
                onVisibleChanged: if (visible) forceActiveFocus()
                function open(item) {
                    if (item.directory) dlg.model.browse(item.path)
                    else dlg.model.chooseFile(item.path)
                }
                Keys.onReturnPressed: if (currentItem) open(currentItem.item)
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_Backspace) { dlg.model.browseUp(); e.accepted = true }
                    else if (e.key === Qt.Key_Escape) { dlg.model.cancelLocate(); list.forceActiveFocus(); e.accepted = true }
                }
                delegate: Rectangle {
                    id: file
                    required property var modelData
                    readonly property var item: modelData
                    width: ListView.view.width
                    height: 24
                    color: ListView.isCurrentItem ? Theme.hover : "transparent"
                    Text {
                        anchors { left: parent.left; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                        text: (file.modelData.directory ? "▸ " : "") + file.modelData.name
                        color: file.modelData.directory ? Theme.textSecondary : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    MouseArea { anchors.fill: parent; onClicked: browser.open(file.modelData) }
                }
            }

            Row {
                spacing: Theme.space2
                SButton {
                    objectName: "missingUndoLocate"
                    visible: dlg.model !== null && dlg.model.canUndoLocate && !dlg.picking
                    text: dlg.model ? dlg.model.undoText : ""
                    implicitHeight: 24
                    onClicked: if (dlg.model) dlg.model.undoLocate()
                }
                SButton {
                    objectName: "missingClose"
                    text: dlg.picking ? "Back" : "Close"
                    implicitHeight: 24
                    onClicked: { if (!dlg.model) return; if (dlg.picking) dlg.model.cancelLocate(); else dlg.model.listOpen = false }
                }
            }
        }
    }
}
