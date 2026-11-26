// SPDX-License-Identifier: GPL-3.0-or-later
//
// The target and scope blocks of the Mix Balance window
// (docs/design/mix-balance-window.md 2.2): Auto / genre / reference, the
// provisional-curve line, the track list with role chips and the leader
// star, the region, Analyse, Stop and the status line. It draws the
// controller's view and sends gestures back; what is enabled, and every
// sentence, is decided by MixBalanceModel.
import QtQuick
import QtQuick.Dialogs
import Sonora

Column {
    id: block
    required property var mb
    property Item popupParent: null
    readonly property var v: mb.view
    readonly property var en: v.enabled
    readonly property var words: ["auto", "rock", "pop", "acoustic", "electronic", "hip-hop", "jazz", "speech", "flat"]
    readonly property var labels: ["Auto (nearest)", "Rock", "Pop", "Acoustic", "Electronic", "Hip-hop", "Jazz",
                                   "Speech", "Flat"]
    property bool asking: false
    spacing: Theme.space2
    objectName: "mixBalanceTarget"

    function submitPath() {
        const p = pathField.text.trim()
        if (p.length === 0) return
        mb.loadReference(p)
        asking = false
        pathField.text = ""
    }

    // --- target ---
    Item {
        width: parent.width
        height: 28
        Text {
            id: targetLabel
            anchors.verticalCenter: parent.verticalCenter
            width: 56
            text: "TARGET"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        ChoiceDropDown {
            id: genre
            objectName: "mixGenre"
            anchors { left: targetLabel.right; verticalCenter: parent.verticalCenter }
            width: 200
            height: 24
            key: "target"
            labels: block.labels
            current: block.v.referenceMode ? -1 : block.words.indexOf(block.v.genre)
            popupParent: block.popupParent
            enabled: block.en.target
            onPicked: (i) => block.mb.setGenre(block.words[i])
        }
        Row {
            id: segments
            anchors { left: genre.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            SButton {
                objectName: "mixTargetGenre"
                width: 96; height: 28
                text: "Genre"
                active: !block.v.referenceMode
                available: block.en.target
                onClicked: if (available) block.mb.setReferenceMode(false)
            }
            SButton {
                objectName: "mixTargetReference"
                width: 96; height: 28
                text: "Reference"
                active: block.v.referenceMode
                available: block.en.target
                onClicked: if (available) block.mb.setReferenceMode(true)
            }
        }
        SButton {
            objectName: "mixChooseFile"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            height: 24; width: 96
            text: "Choose..."
            available: block.en.chooseFile
            active: block.v.state === "no_reference"
            onClicked: if (available) block.asking = true
        }
    }
    // The path field with its Browse button beside it: typing a path stays
    // for the appliance, which has no file manager; the desktop opens one.
    Row {
        visible: block.asking
        width: parent.width
        height: visible ? 28 : 0
        spacing: Theme.space2
        Rectangle {
            width: parent.width - 96 - Theme.space2
            height: 28
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.accent
            TextInput {
                id: pathField
                objectName: "mixPathField"
                anchors { fill: parent; leftMargin: Theme.space2; rightMargin: Theme.space2 }
                verticalAlignment: TextInput.AlignVCenter
                color: Theme.text
                clip: true
                selectByMouse: true
                focus: block.asking
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                onAccepted: block.submitPath()
                Keys.onEscapePressed: block.asking = false
                Text {
                    visible: pathField.text.length === 0
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Path of the reference file, then Enter"
                    color: Theme.textTertiary
                    font: pathField.font
                }
            }
        }
        SButton {
            objectName: "mixBrowseFile"
            width: 96; height: 28
            text: "Browse..."
            onClicked: referenceDialog.open()
            Accessible.name: "Browse for the reference file"
        }
    }
    FileDialog {
        id: referenceDialog
        objectName: "mixReferenceDialog"
        title: "Reference audio"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Audio (*.wav *.bwf *.flac *.aif *.aiff *.ogg *.mp3)", "All files (*)"]
        onAccepted: {
            block.mb.loadReference(selectedFile.toString())
            block.asking = false
        }
    }
    Text {
        visible: block.v.referenceMode && block.v.referenceName.length > 0
        objectName: "mixReferenceName"
        width: parent.width
        height: visible ? 16 : 0
        text: "Reference: " + block.v.referenceName
        elide: Text.ElideMiddle
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    Item {
        width: parent.width
        height: block.v.provisionalLine || block.v.ncTag || block.v.resolvedNote.length > 0 ? 16 : 0
        Text {
            objectName: "mixProvisional"
            visible: block.v.provisionalLine
            anchors.verticalCenter: parent.verticalCenter
            text: "!  " + block.v.provisionalText
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Text {
            visible: block.v.resolvedNote.length > 0 && !block.v.provisionalLine
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.resolvedNote
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Rectangle {  // NC tag
            objectName: "mixNcTag"
            visible: block.v.ncTag
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: 56; height: 16; radius: 2
            color: "transparent"
            border.width: 1
            border.color: Theme.caution
            Text {
                anchors.centerIn: parent
                text: "NC table"
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }
            MouseArea { id: ncArea; anchors.fill: parent; hoverEnabled: true }
            Tip {
                text: "This target table's licence is non-commercial. Check it before you use the result commercially."
                shown: ncArea.containsMouse
            }
        }
    }

    // --- scope ---
    Item {
        width: parent.width
        height: 20
        Text {
            id: scopeLabel
            anchors.verticalCenter: parent.verticalCenter
            text: "SCOPE"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            objectName: "mixScopeCount"
            anchors { left: scopeLabel.right; leftMargin: Theme.space2; verticalCenter: parent.verticalCenter }
            text: block.v.scopeCount
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space1
            SButton {
                objectName: "mixScopeAll"
                width: 48; height: 20; text: "All"
                fontPx: Theme.textCaption; bold: false
                available: block.en.scope
                onClicked: if (available) block.mb.selectAll(true)
            }
            SButton {
                objectName: "mixScopeNone"
                width: 48; height: 20; text: "None"
                fontPx: Theme.textCaption; bold: false
                available: block.en.scope
                onClicked: if (available) block.mb.selectAll(false)
            }
        }
    }
    Rectangle {
        width: parent.width
        height: 96
        radius: Theme.radiusSmall
        color: Theme.raised
        border.color: Theme.borderSubtle
        clip: true
        Text {
            visible: block.v.tracks.length === 0
            anchors { fill: parent; margins: Theme.space2 }
            wrapMode: Text.Wrap
            text: block.v.status
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        ListView {
            id: list
            objectName: "mixScopeList"
            anchors.fill: parent
            model: block.v.tracks
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            delegate: Item {
                id: rowItem
                required property var modelData
                width: list.width
                height: 24
                objectName: "mixScopeRow_" + modelData.id
                Rectangle {  // checkbox, 16 x 16 inside a 24 px hit target
                    x: Theme.space2
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16; radius: 3
                    color: rowItem.modelData.selected ? Theme.accent : "transparent"
                    border.width: 1
                    border.color: rowItem.modelData.selected ? Theme.accent : Theme.borderStrong
                    MouseArea {
                        anchors { fill: parent; margins: -4 }
                        enabled: block.en.scope
                        onClicked: block.mb.setSelected(rowItem.modelData.id, !rowItem.modelData.selected)
                    }
                }
                Text {
                    id: nameText
                    x: 32
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 32 - 72 - 24 - Theme.space3
                    text: rowItem.modelData.name
                    elide: Text.ElideRight
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Rectangle {  // role chip
                    anchors { left: nameText.right; verticalCenter: parent.verticalCenter }
                    width: 72; height: 16; radius: 2
                    color: "transparent"
                    border.width: 1
                    border.color: Theme.borderSubtle
                    Text {
                        anchors.centerIn: parent
                        text: rowItem.modelData.role
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                    }
                    MouseArea { id: roleArea; anchors.fill: parent; hoverEnabled: true }
                    Tip { text: "Role from rules (no model installed)"; shown: roleArea.containsMouse }
                }
                Text {  // leader star
                    objectName: "mixLeader_" + rowItem.modelData.id
                    anchors { right: parent.right; rightMargin: Theme.space1; verticalCenter: parent.verticalCenter }
                    width: 24; height: 24
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: rowItem.modelData.leader ? "★" : "☆"
                    color: rowItem.modelData.leader ? Theme.accent : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle }
                    MouseArea {
                        anchors.fill: parent
                        enabled: block.en.scope
                        onClicked: block.mb.toggleLeader(rowItem.modelData.id)
                    }
                }
            }
        }
    }
    Text {
        visible: block.v.roleNote.length > 0
        width: parent.width
        height: visible ? 14 : 0
        text: block.v.roleNote
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }

    // --- region and the run ---
    Item {
        width: parent.width
        height: 32
        Text {
            objectName: "mixRegionText"
            id: regionText
            anchors.verticalCenter: parent.verticalCenter
            text: block.v.regionText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        Row {
            anchors { left: regionText.right; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
            spacing: Theme.space1
            SButton {
                objectName: "mixWholeSong"
                width: 96; height: 24; text: "Whole song"
                available: block.en.scope
                onClicked: if (available) block.mb.wholeSong()
            }
            SButton {
                objectName: "mixLoudest"
                width: 96; height: 24; text: "Loudest 60 s"
                available: block.en.loudest
                tip: block.en.loudest ? "" : "The loudest 60 s needs a loudness reading of the session, which is not available here."
                onClicked: if (available) block.mb.loudest()
            }
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space2
            SButton {
                objectName: "mixStop"
                visible: block.en.stop
                width: 72; height: 32; text: "Stop"
                onClicked: block.mb.stop()
            }
            SButton {
                objectName: "mixAnalyse"
                width: 96; height: 32; text: "Analyse"
                active: block.en.analyse
                available: block.en.analyse
                onClicked: if (available) block.mb.analyse()
            }
        }
    }
    Item {
        width: parent.width
        visible: block.v.showProgress
        height: visible ? 16 : 0
        Text {
            id: progressText
            objectName: "mixProgressText"
            anchors.verticalCenter: parent.verticalCenter
            text: "SEARCH  " + block.v.progressText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Text {
        objectName: "mixStatus"
        width: parent.width
        height: implicitHeight
        visible: block.v.tracks.length > 0
        wrapMode: Text.Wrap
        text: block.v.status
        color: block.v.held ? Theme.caution : Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
