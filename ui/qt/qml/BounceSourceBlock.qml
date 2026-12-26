// SPDX-License-Identifier: GPL-3.0-or-later
//
// BOUNCE SOURCE (ADR-0263): what the file holds. Main (the mix, as before),
// one entry per bus the unmuted tracks go out on, or the selected tracks; and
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
    BounceChoice {
        objectName: "bounceSources"
        key: "bounceSource"
        owner: block.owner
        options: {
            const list = [{ value: "main", label: "Main (Master)", name: "bounceSrcMain" }]
            if (!block.sourced) return list
            for (const o of block.owner.outputs) {
                list.push({ value: "out:" + o.id, label: o.name, name: "bounceSrcOut_" + o.id })
            }
            list.push({ value: "tracks", label: "Selected tracks", name: "bounceSrcTracks" })
            return list
        }
        value: block.owner.sourceKind !== "output" ? block.owner.sourceKind
                                                  : "out:" + block.owner.outputsOn[0]
        shownText: block.owner.sourceKind !== "output" ? ""
                   : block.owner.outputsOn.length === 0 ? "Choose a bus"
                   : block.owner.outputsOn.length > 1 ? block.owner.outputsOn.length + " outputs" : ""
        onChosen: (v) => {
            if (!v.startsWith("out:")) {
                block.owner.setSource(v)
                return
            }
            // With one file each pickOutput toggles, which the list below does:
            // choosing a bus that is already in must not take it out.
            const id = v.slice(4)
            if (block.owner.sourceKind !== "output" || block.owner.outputsOn.indexOf(id) < 0) {
                block.owner.pickOutput(id)
            }
        }
    }

    // One file per output takes several buses: they are ticked here.
    Flow {
        objectName: "bounceSrcOutList"
        visible: block.sourced && owner.sourceKind === "output" && owner.each
        width: parent.width
        spacing: Theme.space2
        Repeater {
            model: owner.outputs
            SButton {
                required property var modelData
                objectName: "bounceSrcOutTick_" + modelData.id
                text: modelData.name
                width: (block.width - Theme.space2) / 2
                alignLeft: true
                active: owner.outputsOn.indexOf(modelData.id) >= 0
                onClicked: owner.pickOutput(modelData.id)
            }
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
