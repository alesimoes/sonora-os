// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Drum Kit Maker (ADR-0400, docs/design/drum-trigger.md section 2): a kit
// from hit files, or from a song, and the list of saved kits. It draws what
// DrumKitController reports and keeps no state beyond whether it is open.
import QtQuick
import Sonora

Item {
    id: win
    required property var controller
    readonly property var v: controller.view
    readonly property var lb: controller.labels
    objectName: "drumKitWindow"
    visible: false
    anchors.fill: parent
    z: 12
    focus: visible

    function show(track, slot) {
        // Already open: what was chosen and typed stays.
        if (controller.open(track, slot)) saveBar.clear()
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (controller.close()) visible = false
    }

    Connections {
        target: win.controller
        function onCloseRequested() { win.visible = false }
    }

    Keys.onPressed: (e) => {
        const song = v.tab === "song"
        let acted = true
        if (e.key === Qt.Key_Escape) {
            if (v.playing) controller.stopPlay()
            else close()
        } else if (song && (e.key === Qt.Key_Return || e.key === Qt.Key_Enter)) controller.useSelected()
        else if (song && e.key === Qt.Key_Up) controller.step(-1)
        else if (song && e.key === Qt.Key_Down) controller.step(1)
        else if (song && e.key === Qt.Key_Space) v.playing ? controller.stopPlay() : controller.playSelected()
        else if (song && e.key === Qt.Key_O) controller.playInSong()
        else if (song && e.key === Qt.Key_A) controller.accept()
        else if (song && e.key === Qt.Key_R) controller.reject()
        else if (song && e.key === Qt.Key_U) controller.resetHit()
        else if (song && e.key === Qt.Key_Tab) controller.nextDrum()
        else if (song && e.key === Qt.Key_Z && (e.modifiers & Qt.ControlModifier)) controller.undo()
        else acted = false
        e.accepted = acted
    }

    MouseArea { anchors.fill: parent }
    DropArea {
        anchors.fill: parent
        onDropped: (d) => {
            if (win.v.tab === "song" && d.hasUrls && d.urls.length > 0) win.controller.setSource(d.urls[0].toString())
        }
    }

    Rectangle {
        id: sheet
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space4, 1120)
        height: Math.min(parent.height - 2 * Theme.space4, 720)
        radius: Theme.radius
        color: Theme.panel
        border.color: Theme.borderStrong
        MouseArea { anchors.fill: parent; onClicked: win.forceActiveFocus() }

        Item {
            id: header
            x: Theme.space3
            width: parent.width - 2 * Theme.space3
            height: 40
            Text {
                id: title
                anchors.verticalCenter: parent.verticalCenter
                text: win.lb.title
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textTitle; weight: Font.DemiBold }
            }
            Row {
                anchors { left: title.right; leftMargin: Theme.space4; verticalCenter: parent.verticalCenter }
                spacing: Theme.space1
                Repeater {
                    model: [["files", win.lb.tabFiles], ["song", win.lb.tabSong], ["kits", win.lb.tabKits]]
                    SButton {
                        required property var modelData
                        objectName: "drumKitTab_" + modelData[0]
                        text: modelData[1]
                        active: win.v.tab === modelData[0]
                        onClicked: win.controller.setTab(modelData[0])
                    }
                }
            }
            SButton {
                objectName: "drumKitClose"
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: win.lb.close
                onClicked: win.close()
            }
        }

        Item {
            id: body
            anchors { top: header.bottom; left: parent.left; right: parent.right; bottom: notice.top
                      leftMargin: Theme.space3; rightMargin: Theme.space3; bottomMargin: Theme.space2 }

            Item {
                id: filesPane
                visible: win.v.tab === "files"
                anchors { fill: parent; bottomMargin: saveBar.height + Theme.space2 }
                Text {
                    id: hint
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: win.lb.filesHint
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                DrumKitBrowser {
                    id: browser
                    anchors { top: hint.bottom; topMargin: Theme.space2; left: parent.left
                              bottom: parent.bottom }
                    width: Math.round(parent.width * 0.55)
                    controller: win.controller
                }
                Column {
                    id: chosen
                    anchors { top: browser.top; bottom: parent.bottom; left: browser.right
                              leftMargin: Theme.space3; right: parent.right }
                    spacing: Theme.space2
                    Repeater {
                        id: chosenDrums
                        model: win.controller.drums
                        DrumKitHitList {
                            required property var modelData
                            width: chosen.width
                            height: (chosen.height - (chosenDrums.count - 1) * chosen.spacing) / Math.max(1, chosenDrums.count)
                            controller: win.controller
                            drum: modelData.key
                            label: modelData.label
                            rows: win.v.files[modelData.key]
                        }
                    }
                }
            }

            DrumKitSongPane {
                visible: win.v.tab === "song"
                anchors { fill: parent; bottomMargin: saveBar.height + Theme.space2 }
                controller: win.controller
            }

            DrumKitList {
                visible: win.v.tab === "kits"
                anchors.fill: parent
                controller: win.controller
                manage: true
            }

            DrumKitSaveBar {
                id: saveBar
                visible: win.v.tab !== "kits"
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                controller: win.controller
            }
        }

        Rectangle {
            id: notice
            objectName: "drumKitNotice"
            visible: win.v.notice.length > 0
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Theme.space3 }
            height: visible ? Math.max(28, message.implicitHeight + 8) : 0
            radius: Theme.radiusSmall
            color: Theme.sunken
            border.color: Theme.caution
            Text {
                id: message
                anchors { left: parent.left; leftMargin: Theme.space2; right: dismiss.left
                          rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                text: win.v.notice
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            SButton {
                id: dismiss
                anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
                text: "x"
                onClicked: win.controller.dismissNotice()
            }
        }
    }
}
