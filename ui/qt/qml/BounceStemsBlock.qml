// SPDX-License-Identifier: GPL-3.0-or-later
//
// Export Stems (ADR-0085), kept for an engine without "mix.bounce.source":
// hidden unless the engine has it. With the source capability the Bounce
// Source block's "one file each" replaces it.
import QtQuick
import Sonora

Column {
    id: block
    required property var owner
    width: parent.width
    spacing: Theme.space2

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    // --- Export Stems (ADR-0085): hidden unless the engine has it ---
    Overline { text: "STEMS"; visible: owner.shell.stemsAvailable }
    Row {
        visible: owner.shell.stemsAvailable
        spacing: Theme.space2
        SButton {
            objectName: "stemsByTrack"
            text: "By track"; implicitWidth: 120
            active: owner.stemsBy === "track"
            onClicked: owner.stemsBy = "track"
        }
        SButton {
            objectName: "stemsByOutput"
            text: "By output"; implicitWidth: 120
            active: owner.stemsBy === "output"
            onClicked: owner.stemsBy = "output"
        }
    }
    Flow {
        objectName: "stemsTracks"
        visible: owner.shell.stemsAvailable && owner.stemsBy === "track"
        width: parent.width
        spacing: Theme.space2
        Repeater {
            model: owner.session.trackNames
            SButton {
                required property int index
                required property string modelData
                objectName: "stemsTrack_" + index
                text: modelData; implicitWidth: 96
                active: owner.stemsOff.indexOf(index) < 0
                onClicked: owner.toggleStemTrack(index)
            }
        }
    }
    Text {
        objectName: "stemsHelp"
        visible: owner.shell.stemsAvailable
        width: parent.width
        wrapMode: Text.Wrap
        text: (owner.stemsBy === "track"
               ? "One file per checked track. "
               : "One file per output the tracks feed (each bus and the master). ")
              + "Offline only, with the file, depth, rate, dither and name above; the files go in a folder named after the name. "
              + "Stems are not the mix: bus processing that depends on level (a compressor, say) acts on each stem alone, so their sum differs from the bounced mix."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
    SButton {
        objectName: "stemsStart"
        visible: owner.shell.stemsAvailable
        text: "Export Stems"; implicitWidth: 120
        available: !owner.realTime && !owner.shell.bounceRunning
                   && (owner.stemsBy === "output" || owner.stemsChecked().length > 0)
        onClicked: {
            owner.shell.startStems(owner.realTime, owner.stemsBy,
                                 owner.stemsBy === "track" ? owner.stemsChecked() : [],
                                 owner.file, owner.bits, owner.rate, owner.dither, owner.nameInput.text,
                                 owner.kbps)
            owner.nameInput.focus = false
        }
    }
    Text {
        objectName: "stemsRealTimeNote"
        visible: owner.shell.stemsAvailable && owner.realTime
        width: parent.width
        wrapMode: Text.Wrap
        text: "Stems render offline only: choose Offline above."
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
