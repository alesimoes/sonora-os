// SPDX-License-Identifier: GPL-3.0-or-later
//
// Step 1 of the Sync Tracks window: everything the analysis is made with.
// What the tracks follow, how hard it corrects (a preset, its meaning in
// one line, the numbers behind it under Advanced), Align drums with its
// kit preset, and Write the tempo map, which the alignment targets and so
// must be chosen before Analyse. Changing any of these after an analysis
// drops its results (the controller's invalidate). Draws what
// SyncTracksController says.
import QtQuick
import Sonora

Item {
    id: step
    required property var st
    required property bool running
    objectName: "stStepSetup"

    function trackName(id) {
        const t = st.audioTracks
        for (let i = 0; i < t.length; ++i) if (t[i].id === id) return t[i].name
        return id
    }

    component RowLabel: Text {
        anchors.verticalCenter: parent.verticalCenter
        width: 46
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }

    Column {
        id: rows
        width: parent.width
        spacing: Theme.space1

        // What the tracks follow.
        Row {
            id: controls
            spacing: Theme.space2
            height: 30
            RowLabel { text: "Follow" }
            SButton {
                objectName: "stRefAuto"
                text: "Automatic"
                active: step.st.reference === "auto"
                available: !step.running
                onClicked: if (available) step.st.setReference("auto")
            }
            SButton {
                objectName: "stRefGrid"
                text: "Session grid"
                active: step.st.reference === "grid"
                available: !step.running
                onClicked: if (available) step.st.setReference("grid")
            }
            SButton {
                objectName: "stRefTrack"
                text: step.st.reference === "track" && step.st.referenceTrack.length > 0
                      ? "Track: " + step.trackName(step.st.referenceTrack) : "A track..."
                active: step.st.reference === "track"
                available: !step.running
                onClicked: if (available) trackPick.visible = !trackPick.visible
            }
        }

        // How hard it corrects.
        Row {
            id: feelRow
            objectName: "stFeelRow"
            spacing: Theme.space2
            height: 30
            RowLabel { text: "Preset" }
            Repeater {
                model: [{ key: "tight", label: "Tight" }, { key: "natural", label: "Natural" }, { key: "loose", label: "Loose" }]
                SButton {
                    required property var modelData
                    objectName: "stPreset_" + modelData.key
                    text: modelData.label
                    active: step.st.preset === modelData.key
                    available: !step.running
                    onClicked: if (available) step.st.setPreset(modelData.key)
                }
            }
            SButton {
                objectName: "stAdvanced"
                text: advRow.visible ? "Advanced ▾" : "Advanced ▸"
                onClicked: advRow.visible = !advRow.visible
            }
            Text {
                objectName: "stPresetCaption"
                anchors.verticalCenter: parent.verticalCenter
                text: step.st.presetCaption
                color: step.st.preset === "custom" ? Theme.text : Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
        Item {
            width: parent.width
            height: advRow.visible ? advRow.height : 0
            SyncTracksAdvancedRow {
                id: advRow
                x: 46 + Theme.space2
                st: step.st
                running: step.running
            }
        }

        // Phase 2: Align drums and its kit preset (off by default).
        SyncDrumsRow {
            drums: step.st.drums
            running: step.running
        }

        // The map the alignment targets: chosen here, before Analyse.
        Row {
            objectName: "stTempoMapRow"
            visible: step.st.drums.alignDrums
            spacing: Theme.space2
            height: visible ? 30 : 0
            Item { width: 46; height: 1 }
            SButton {
                objectName: "stWriteTempoMap"
                text: (step.st.drums.writeTempoMap ? "✓ " : "") + "Write the tempo map"
                active: step.st.drums.writeTempoMap
                available: !step.running && step.st.drums.alignDrums
                onClicked: if (available) step.st.drums.setWriteTempoMap(!step.st.drums.writeTempoMap)
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "One tempo entry per window found, so the click and the ruler follow the performance."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
        Text {
            objectName: "stMusicalWarning"
            visible: step.st.drums.musicalWarning
            x: 46 + Theme.space2
            width: parent.width - x
            elide: Text.ElideRight
            text: "MIDI and instrument tracks follow the new map; their notes may move against the audio."
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }

        Text {
            objectName: "stHint"
            width: parent.width
            topPadding: Theme.space2
            wrapMode: Text.WordWrap
            text: step.running
                  ? "Listening to every audio track. Nothing in the session changes while this runs; Cancel stops it."
                  : "Analyse listens to every audio track, finds the tempo and where each one drifts from the "
                    + "reference, and shows what it would do. "
                    + (step.st.drums.alignDrums ? "Next you confirm the kit, then review. " : "Next you review it. ")
                    + "Nothing changes until you press Apply, and Apply is one undo step."
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
    }

    // The track chooser, over the rows under it.
    Column {
        id: trackPick
        objectName: "stTrackPick"
        visible: false
        z: 5
        x: 260
        y: controls.height
        Repeater {
            model: step.st.audioTracks
            SButton {
                required property var modelData
                objectName: "stPick_" + modelData.id
                width: 200
                text: modelData.name
                onClicked: { step.st.setReferenceTrack(modelData.id); trackPick.visible = false }
            }
        }
    }
}
