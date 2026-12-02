// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2 of the Sync Tracks window (design 18.8), three columns side by
// side: the kit list to confirm (nothing reaches the drums until it is
// confirmed), the tempo windows with "Write the tempo map (N windows)" and
// "Restore the previous tempo", and the run-overs (each a jump to its
// place) with the kit figures. Draws what SyncDrumsController says.
import QtQuick
import Sonora

Item {
    id: panel
    required property var drums
    required property bool running
    objectName: "stDrumsPanel"
    visible: drums.alignDrums
    height: visible ? 196 : 0
    clip: true

    // Column widths: the kit, the windows; the run-overs take the rest.
    readonly property var cols: [280, 380]
    readonly property int gap: Theme.space3
    readonly property int restWidth: Math.max(160, width - cols[0] - cols[1] - 2 * gap)

    component Heading: Text {
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall; weight: Font.DemiBold }
    }
    component Line: Text {
        width: parent ? parent.width : 0
        elide: Text.ElideRight
        color: Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: Theme.sunken
    }

    // The kit list.
    Item {
        id: kitCol
        x: Theme.space2
        y: Theme.space1
        width: panel.cols[0]
        height: panel.height - 2 * Theme.space1
        Heading { id: kitHead; text: "Kit (tick the tracks that move together)" }
        Text {
            objectName: "stKitHint"
            anchors { top: kitHead.bottom; topMargin: Theme.space1; left: parent.left; right: parent.right }
            visible: panel.drums.kit.length === 0
            wrapMode: Text.WordWrap
            text: "Analyse proposes the kit. Tick or untick tracks (a reverb return too), confirm, and analyse again."
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        ListView {
            id: kitList
            objectName: "stKitList"
            anchors { top: kitHead.bottom; topMargin: Theme.space1; left: parent.left; right: parent.right; bottom: kitFoot.top }
            clip: true
            model: panel.drums.kit
            delegate: Row {
                required property var modelData
                required property int index
                objectName: "stKit_" + modelData.id
                height: 24
                spacing: Theme.space1
                SButton {
                    objectName: "stKitTick_" + modelData.id
                    width: 24
                    text: modelData.ticked ? "✓" : ""
                    active: modelData.ticked
                    available: !panel.running
                    onClicked: if (available) panel.drums.setKitTicked(modelData.id, !modelData.ticked)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 150
                    elide: Text.ElideRight
                    text: modelData.name
                    color: modelData.ticked ? Theme.text : Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 90
                    elide: Text.ElideRight
                    text: modelData.role.length > 0 ? modelData.role : (modelData.linked.length > 0 ? "with " + modelData.linked : "")
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }
        }
        Row {
            id: kitFoot
            anchors { bottom: parent.bottom; left: parent.left }
            height: 28
            spacing: Theme.space2
            SButton {
                objectName: "stKitConfirm"
                text: "Confirm kit"
                active: panel.drums.kitConfirmed
                available: !panel.running && panel.drums.kit.length > 0
                onClicked: if (available) panel.drums.confirmKit()
            }
            Text {
                objectName: "stKitState"
                anchors.verticalCenter: parent.verticalCenter
                text: panel.drums.kitConfirmed ? "Confirmed" : (panel.drums.kit.length > 0 ? "Not confirmed" : "")
                color: panel.drums.kitConfirmed ? Theme.text : Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }

    // The windowed tempo and the map.
    Item {
        id: tempoCol
        x: kitCol.x + panel.cols[0] + panel.gap
        y: Theme.space1
        width: panel.cols[1]
        height: panel.height - 2 * Theme.space1
        Heading { id: tempoHead; text: "Tempo windows" }
        Column {
            id: tempoTop
            anchors { top: tempoHead.bottom; topMargin: Theme.space1; left: parent.left; right: parent.right }
            spacing: 2
            Line { objectName: "stDrumsLine"; visible: text.length > 0; text: panel.drums.drumsLine; color: Theme.textSecondary }
            Line { objectName: "stOneTempo"; visible: text.length > 0; text: panel.drums.oneTempo }
        }
        ListView {
            id: windowList
            objectName: "stWindows"
            anchors { top: tempoTop.bottom; topMargin: 2; left: parent.left; right: parent.right; bottom: tempoFoot.top }
            clip: true
            visible: panel.drums.windowCount > 1
            model: panel.drums.windows
            delegate: Text {
                required property var modelData
                required property int index
                objectName: "stWindow_" + index
                width: windowList.width
                height: 20
                elide: Text.ElideRight
                text: modelData.text
                color: modelData.used ? Theme.text : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textBody }
            }
        }
        Column {
            id: tempoFoot
            anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
            spacing: 2
            Text {
                objectName: "stMusicalWarning"
                visible: panel.drums.musicalWarning
                width: parent.width
                elide: Text.ElideRight
                text: "MIDI and instrument tracks follow the new map; their notes may move against the audio."
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Row {
                height: 28
                spacing: Theme.space2
                SButton {
                    objectName: "stWriteTempoMap"
                    text: (panel.drums.writeTempoMap ? "✓ " : "") + panel.drums.writeLabel
                    active: panel.drums.writeTempoMap
                    available: !panel.running && panel.drums.alignDrums
                    onClicked: if (available) panel.drums.setWriteTempoMap(!panel.drums.writeTempoMap)
                }
                SButton {
                    objectName: "stRestoreTempo"
                    text: "Restore the previous tempo"
                    available: panel.drums.canRestoreTempo
                    onClicked: if (available) panel.drums.restoreTempo()
                }
            }
        }
    }

    // Run-overs and what the kit alignment did.
    Item {
        id: runCol
        x: tempoCol.x + panel.cols[1] + panel.gap
        y: Theme.space1
        width: panel.restWidth - Theme.space2
        height: panel.height - 2 * Theme.space1
        Heading { id: runHead; text: "Run-over kicks (click to go there)" }
        ListView {
            id: runList
            objectName: "stRunovers"
            anchors { top: runHead.bottom; topMargin: Theme.space1; left: parent.left; right: parent.right; bottom: figuresText.top }
            clip: true
            model: panel.drums.runovers
            delegate: Text {
                required property var modelData
                required property int index
                objectName: "stRunover_" + index
                width: runList.width
                height: 20
                elide: Text.ElideRight
                text: modelData.text
                color: modelData.fixed ? Theme.text : Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                MouseArea { anchors.fill: parent; onClicked: panel.drums.locateRunover(parent.index) }
            }
        }
        Text {
            id: figuresText
            objectName: "stKitFigures"
            anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
            height: text.length > 0 ? 20 : 0
            elide: Text.ElideRight
            text: panel.drums.figures
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
