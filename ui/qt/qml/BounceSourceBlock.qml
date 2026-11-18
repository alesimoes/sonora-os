// SPDX-License-Identifier: GPL-3.0-or-later
//
// BOUNCE SOURCE (ADR-0263): what the file holds. Main (the mix, as before),
// one row per bus the unmuted tracks go out on, or the selected tracks; and
// whether a bus or track list is one summed file or one file each. The state
// lives on the window (`owner`). Offered only when the engine announced
// "mix.bounce.source": without it the window bounces the main mix alone and
// says so, instead of sending words the engine does not know.
import QtQuick
import Sonora

Column {
    id: block
    required property var owner
    width: parent.width
    spacing: Theme.space2

    readonly property bool sourced: owner.shell.bounceSourceAvailable

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    Overline { text: "BOUNCE SOURCE" }
    Flow {
        objectName: "bounceSources"
        width: parent.width
        spacing: Theme.space2
        SButton {
            objectName: "bounceSrcMain"
            text: "Main (Master)"; implicitWidth: 120
            active: owner.sourceKind === "main"
            onClicked: owner.setSource("main")
        }
        Repeater {
            model: block.sourced ? owner.outputs : []
            SButton {
                required property var modelData
                objectName: "bounceSrcOut_" + modelData.id
                text: modelData.name; implicitWidth: 120
                active: owner.sourceKind === "output" && owner.outputsOn.indexOf(modelData.id) >= 0
                onClicked: owner.pickOutput(modelData.id)
            }
        }
        SButton {
            objectName: "bounceSrcTracks"
            visible: block.sourced
            text: "Selected tracks"; implicitWidth: 120
            active: owner.sourceKind === "tracks"
            onClicked: owner.setSource("tracks")
        }
    }

    Flow {
        objectName: "bounceSrcTrackList"
        visible: block.sourced && owner.sourceKind === "tracks"
        width: parent.width
        spacing: Theme.space2
        Repeater {
            model: owner.session.trackNames
            SButton {
                required property int index
                required property string modelData
                objectName: "bounceSrcTrack_" + index
                text: modelData; implicitWidth: 96
                active: owner.tracksOn.indexOf(index) >= 0
                onClicked: owner.toggleSourceTrack(index)
            }
        }
    }

    Row {
        objectName: "bounceEachChoice"
        visible: block.sourced && owner.sourceKind !== "main"
        spacing: Theme.space2
        SButton {
            objectName: "bounceSummed"
            text: "Summed into one file"; implicitWidth: 160
            active: !owner.each
            onClicked: owner.setEach(false)
        }
        SButton {
            objectName: "bounceEach"
            text: owner.sourceKind === "output" ? "One file per output" : "One file per track"
            implicitWidth: 160
            active: owner.each
            onClicked: owner.setEach(true)
        }
    }

    Text {
        objectName: "bounceSourceHelp"
        width: parent.width
        wrapMode: Text.Wrap
        text: block.sourced
              ? owner.sourceSummary()
              : "This engine bounces the main mix only"
                + (owner.shell.stemsAvailable ? "; Export Stems below writes one file per track or output." : ".")
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
}
