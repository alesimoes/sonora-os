// SPDX-License-Identifier: GPL-3.0-or-later
//
// A kit from a song: the file, what it is, Analyze, then the hits of each
// drum, best first, with the reason on the row. Nothing is accepted for the
// user.
import QtQuick
import Sonora

Item {
    id: pane
    required property var controller
    readonly property var v: controller.view
    readonly property var lb: controller.labels
    property bool choosing: false
    readonly property bool reviewed: v.state === "reviewed" || v.state === "building"

    component Caption: Text {
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    component Field: Rectangle {
        property alias text: input.text
        signal edited()
        width: 56
        height: 24
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: input.activeFocus ? Theme.accent : Theme.borderSubtle
        TextInput {
            id: input
            anchors { fill: parent; margins: 4 }
            clip: true
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            validator: RegularExpressionValidator { regularExpression: /[0-9]*\.?[0-9]*/ }
            onTextEdited: parent.edited()
        }
    }

    Column {
        id: setup
        width: parent.width
        spacing: Theme.space2
        Item {
            width: parent.width
            height: 24
            SButton {
                id: choose
                objectName: "drumKitChooseSong"
                text: pane.lb.chooseFile
                available: !pane.v.busy
                onClicked: if (!pane.v.busy) pane.choosing = !pane.choosing
            }
            Caption {
                anchors { left: choose.right; leftMargin: Theme.space2; right: parent.right
                          verticalCenter: parent.verticalCenter }
                elide: Text.ElideMiddle
                text: pane.v.source.length > 0 ? pane.v.source : pane.lb.sourceNone
            }
        }
        Flow {
            width: parent.width
            spacing: Theme.space1
            Repeater {
                model: [["mix", pane.lb.kindMix], ["drums", pane.lb.kindDrums]]
                           .concat(pane.controller.drums.map((d) => [d.key, d.only]))
                SButton {
                    required property var modelData
                    objectName: "drumKitKind_" + modelData[0]
                    text: modelData[1]
                    active: pane.v.kind === modelData[0]
                    onClicked: pane.controller.setKind(modelData[0])
                }
            }
            Caption { height: 24; verticalAlignment: Text.AlignVCenter; text: "  " + pane.lb.from }
            Field { id: from; onEdited: pane.controller.setRegion(from.text, to.text) }
            Caption { height: 24; verticalAlignment: Text.AlignVCenter; text: pane.lb.to }
            Field { id: to; onEdited: pane.controller.setRegion(from.text, to.text) }
            SButton {
                text: pane.lb.whole
                onClicked: { from.text = ""; to.text = ""; pane.controller.setRegion("", "") }
            }
            SButton {
                objectName: "drumKitAnalyze"
                text: pane.v.state === "analyzing" ? pane.lb.stop : pane.lb.analyze
                available: pane.v.state === "analyzing" || (pane.v.source.length > 0 && !pane.v.busy)
                onClicked: {
                    if (pane.v.state === "analyzing") pane.controller.stopRun()
                    else if (pane.v.source.length > 0) pane.controller.analyze()
                }
            }
        }
        Caption {
            objectName: "drumKitSongMessage"
            width: parent.width
            wrapMode: Text.WordWrap
            visible: text.length > 0
            color: pane.v.state === "analyzing" ? Theme.text : Theme.caution
            text: pane.v.state === "analyzing" ? pane.lb.analyzing
                  : pane.v.separator.length > 0 ? pane.v.separator
                  : pane.v.kind === "mix" ? pane.lb.songCaution : ""
        }
    }

    Item {
        id: review
        visible: pane.reviewed && !pane.choosing
        anchors { top: setup.bottom; topMargin: Theme.space2; left: parent.left; right: parent.right
                  bottom: parent.bottom }

        Row {
            id: drums
            spacing: Theme.space1
            Repeater {
                model: pane.controller.drums
                SButton {
                    required property var modelData
                    objectName: "drumKitDrum_" + modelData.key
                    // Only what this source was searched for.
                    visible: pane.v.drums.indexOf(modelData.key) >= 0
                    text: modelData.label
                    active: pane.v.drum === modelData.key
                    onClicked: pane.controller.setDrum(modelData.key)
                }
            }
        }
        ListView {
            id: hits
            objectName: "drumKitSongHits"
            anchors { top: drums.bottom; topMargin: Theme.space1; left: parent.left; bottom: parent.bottom
                      right: side.left; rightMargin: Theme.space3 }
            clip: true
            spacing: 2
            model: pane.controller.hits
            delegate: Rectangle {
                id: row
                required property var modelData
                width: hits.width
                height: 40
                radius: Theme.radiusSmall
                color: modelData.selected ? Theme.hover : Theme.sunken
                border.color: modelData.inKit ? Theme.accent : "transparent"
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        pane.controller.select(row.modelData.id)
                        pane.controller.playSelected()
                    }
                }
                Column {
                    anchors { left: parent.left; right: parent.right; margins: Theme.space2
                              verticalCenter: parent.verticalCenter }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        // A mark and a word, never colour alone.
                        text: (row.modelData.state === "rejected" ? "x  "
                               : row.modelData.state === "found" ? "-  " : "*  ")
                              + row.modelData.score + "  " + row.modelData.verdict + "  " + row.modelData.time
                        color: row.modelData.state === "rejected" ? Theme.textTertiary : Theme.text
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        visible: text.length > 0
                        text: row.modelData.reasons
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                    }
                }
            }
        }
        Column {
            id: side
            anchors { top: parent.top; right: parent.right }
            width: Math.min(340, parent.width * 0.45)
            spacing: Theme.space2
            Caption { width: parent.width; wrapMode: Text.WordWrap; text: pane.v.detail }
            Flow {
                width: parent.width
                spacing: Theme.space1
                SButton {
                    text: pane.lb.play
                    available: pane.v.hasSelection
                    onClicked: pane.controller.playSelected()
                }
                SButton { text: pane.lb.inSong; onClicked: pane.controller.playInSong() }
                SButton { text: pane.lb.stop; onClicked: pane.controller.stopPlay() }
                SButton {
                    objectName: "drumKitAccept"
                    text: pane.lb.accept + " (A)"
                    onClicked: pane.controller.accept()
                }
                SButton {
                    objectName: "drumKitReject"
                    text: pane.lb.reject + " (R)"
                    onClicked: pane.controller.reject()
                }
                SButton { text: pane.lb.reset + " (U)"; onClicked: pane.controller.resetHit() }
                SButton {
                    objectName: "drumKitUndo"
                    text: pane.lb.undo
                    available: pane.v.canUndo
                    onClicked: pane.controller.undo()
                }
            }
            Flow {
                width: parent.width
                spacing: Theme.space1
                SButton {
                    objectName: "drumKitUse"
                    text: pane.lb.useThis
                    active: pane.v.mode === "single"
                    onClicked: pane.controller.useSelected()
                }
                SButton {
                    text: pane.lb.modeComposite
                    active: pane.v.mode === "composite"
                    available: pane.v.hasComposite
                    onClicked: pane.controller.setMode(pane.v.drum, "composite")
                }
                SButton {
                    visible: pane.v.hasComposite
                    text: pane.lb.play + " " + pane.lb.modeComposite
                    onClicked: pane.controller.playComposite()
                }
                SButton {
                    text: pane.lb.modeSet
                    active: pane.v.mode === "set"
                    onClicked: pane.controller.setMode(pane.v.drum, "set")
                }
                SButton {
                    text: pane.lb.modeNone
                    active: pane.v.mode === "none"
                    onClicked: pane.controller.setMode(pane.v.drum, "none")
                }
            }
        }
    }

    Rectangle {
        visible: pane.choosing
        anchors { top: setup.bottom; topMargin: Theme.space2; left: parent.left; right: parent.right
                  bottom: parent.bottom }
        color: Theme.panel
        DrumKitBrowser {
            anchors.fill: parent
            controller: pane.controller
            choosing: true
            onChosen: (path) => { pane.controller.setSource(path); pane.choosing = false }
        }
    }
}
