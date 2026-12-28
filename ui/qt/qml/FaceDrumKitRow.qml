// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger's kit row: the kit the insert holds as the engine says it
// (InsertModel.drumKit), the kits kept on this computer to pick by name,
// Load... for any file, and Make a kit...
import QtQuick
import QtQuick.Dialogs
import Sonora

Item {
    id: row
    required property FaceBridge face
    // Whether the shell has the Kit Maker window.
    property bool kitMakerAvailable: false
    signal kitMakerClicked()

    readonly property var panel: face.inserts !== null ? face.inserts.drumKit : null
    readonly property var kit: panel !== null ? panel.view : ({})
    readonly property bool offered: kit.offered === true
    readonly property bool loaded: offered && kit.path !== "" && kit.name !== undefined && kit.name !== ""
    readonly property bool snare: face.now("drum").step === 1
    readonly property var piece: loaded ? (snare ? kit.snare : kit.kick) : undefined
    readonly property bool missingDrum: piece !== undefined && piece.layers === 0
    readonly property bool failed: offered && kit.error !== ""
    // What the row says, and whether it is a warning.
    readonly property string words: !offered ? "Waiting for the engine to offer kit files."
        : failed ? kit.error
        : kit.busy ? "Loading the kit..."
        : !loaded ? "No kit loaded: the track passes unchanged."
        : missingDrum ? "This kit has no " + (snare ? "snare" : "kick") + ": the track passes unchanged."
        : kit.name
    readonly property bool warning: failed || missingDrum
    readonly property bool noKit: offered && !loaded && !kit.busy

    function plural(n, word) { return n + " " + word + (n === 1 ? "" : "s") }

    objectName: "drumKitRow"
    width: 592
    height: 30
    z: menu.visible ? 80 : 0

    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "KIT"; color: "#d9dcde"
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.6 }
    }
    Rectangle {
        x: 28; width: 366; height: parent.height; radius: 3
        color: "#0f1213"; border.color: "#050606"
        Text {
            objectName: "drumKitName"
            anchors { left: parent.left; leftMargin: 8; right: takes.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
            text: row.words
            color: row.warning ? Theme.caution : "#e6e9ea"
            elide: Text.ElideRight
            maximumLineCount: 2
            wrapMode: Text.Wrap
            font { family: Theme.fontFamily; pixelSize: row.warning ? 9 : 11 }
            Accessible.role: row.warning ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: text
        }
        Text {
            id: takes
            objectName: "drumKitTakes"
            anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
            text: row.piece === undefined || row.missingDrum ? "\u25be"
                  : row.plural(row.piece.layers, "layer") + ", " + row.plural(row.piece.takes, "take") + "  \u25be"
            color: "#8d9598"
            font { family: Theme.fontFamily; pixelSize: 9 }
        }
        MouseArea {
            id: nameArea
            objectName: "drumKitMenuArea"
            anchors.fill: parent
            enabled: row.offered
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                if (!menu.visible) menu.kits = row.panel.kits()
                menu.visible = !menu.visible
            }
        }
        Tip {
            scale: 1 / row.face.drawScale
            transformOrigin: Item.Top
            text: row.words + "\nClick to pick a kit kept on this computer."
            shown: nameArea.containsMouse && !menu.visible
            delay: 600
        }
    }

    component RowButton: Rectangle {
        id: button
        property string label
        property string hint
        property bool usable: true
        property bool lit: false
        signal clicked()
        height: 30; radius: 3
        color: lit ? "#d9dcde" : area.pressed ? "#3a3e41" : "#2a2d30"
        border.color: "#0b0c0d"
        opacity: usable ? 1 : 0.45
        Accessible.role: Accessible.Button
        Accessible.name: label
        Text {
            anchors.centerIn: parent
            text: button.label
            color: button.lit ? "#17191a" : "#e6e9ea"
            font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            onClicked: if (button.usable) button.clicked()
        }
        Tip {
            scale: 1 / row.face.drawScale
            transformOrigin: Item.Top
            text: button.hint
            shown: area.containsMouse
            delay: 500
        }
    }

    RowButton {
        objectName: "drumKitLoad"
        x: 400; width: 76
        label: "Load..."
        usable: row.offered
        hint: row.offered ? "Load a kit file (.askit)" : "This engine does not offer kit files"
        onClicked: dialog.open()
    }
    RowButton {
        objectName: "drumKitMake"
        x: 482; width: 110
        label: "Make a kit..."
        usable: row.kitMakerAvailable
        lit: row.noKit && usable
        hint: row.kitMakerAvailable ? "Cut kick and snare hits from a song or a drum track"
                                    : "The Drum Kit Maker is not in this version"
        onClicked: row.kitMakerClicked()
    }

    Rectangle {
        id: menu
        property var kits: []
        objectName: "drumKitMenu"
        visible: false
        x: 28; y: row.height + 2; width: 366
        height: Math.min(8, Math.max(1, kits.length)) * 22 + 4
        color: Theme.raised
        border.color: Theme.borderStrong
        radius: Theme.radiusSmall
        Text {
            visible: menu.kits.length === 0
            anchors.centerIn: parent
            text: "No kit is kept on this computer yet."
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: 10 }
        }
        ListView {
            anchors { fill: parent; margins: 2 }
            clip: true
            model: menu.kits
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                id: entry
                required property var modelData
                required property int index
                readonly property bool damaged: modelData.problem !== ""
                objectName: "drumKitEntry_" + index
                width: ListView.view.width
                height: 22
                color: entryArea.containsMouse && !damaged ? Theme.hover : "transparent"
                Text {
                    anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: entry.damaged ? entry.modelData.name + ": " + entry.modelData.problem : entry.modelData.name
                    color: entry.damaged ? Theme.caution : Theme.text
                    font { family: Theme.fontFamily; pixelSize: 10 }
                }
                MouseArea {
                    id: entryArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (entry.damaged) return
                        menu.visible = false
                        row.panel.choose(entry.modelData.path)
                    }
                }
            }
        }
    }

    FileDialog {
        id: dialog
        objectName: "drumKitDialog"
        title: "Load a drum kit"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Drum kit (*.askit)"]
        onAccepted: row.panel.choose(selectedFile.toString())
    }
}
