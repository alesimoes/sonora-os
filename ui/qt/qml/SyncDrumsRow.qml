// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Align drums" (Phase 2, design 18.8): off by default, with the kit preset
// beside it once on. Draws what SyncDrumsController says.
import QtQuick
import Sonora

Row {
    id: row
    required property var drums
    required property bool running
    objectName: "stDrumsRow"
    spacing: Theme.space2
    height: 30

    Text {
        anchors.verticalCenter: parent.verticalCenter
        width: 46
        text: "Drums"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    SButton {
        objectName: "stAlignDrums"
        text: row.drums.alignDrums ? "Align drums: on" : "Align drums: off"
        active: row.drums.alignDrums
        available: !row.running
        onClicked: if (available) row.drums.setAlignDrums(!row.drums.alignDrums)
    }
    Repeater {
        model: row.drums.alignDrums
               ? [{ key: "minimal", label: "Minimal" }, { key: "natural", label: "Natural" }, { key: "tight", label: "Tight" }]
               : []
        SButton {
            required property var modelData
            objectName: "stKitPreset_" + modelData.key
            text: modelData.label
            active: row.drums.kitPreset === modelData.key
            available: !row.running
            onClicked: if (available) row.drums.setKitPreset(modelData.key)
        }
    }
    Text {
        objectName: "stKitPresetCaption"
        anchors.verticalCenter: parent.verticalCenter
        visible: row.drums.alignDrums
        text: row.drums.kitPreset === "minimal"
              ? "Moves only the hits outside the tolerance and the run-over kicks, to its edge."
              : row.drums.kitPreset === "natural"
                ? "Every hit beyond 5 ms ends at 20 % of its deviation."
                : "Every hit beyond 5 ms goes onto the grid."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
