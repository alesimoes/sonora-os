// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the two Tone Match windows live: the guitar window (ADR-0309) and
// the kick and snare window (ADR-0325). Split out of Main.qml. Each window
// loads only when its controller is attached, and opens on a display track
// from the insert menu. Both ask for the insert panel through one signal.
import QtQuick
import Sonora

Item {
    id: host
    property var guitar: null
    property var drum: null
    signal insertPanelRequested(int track, int slot)

    function showGuitar(track) { if (guitarLoader.item) guitarLoader.item.show(track) }
    function showDrum(track) { if (drumLoader.item) drumLoader.item.show(track) }

    // --- Tone Match (ADR-0309) ---------------------------------------------------
    Loader {
        id: guitarLoader
        objectName: "toneMatchLoader"
        anchors.fill: parent
        z: 12
        active: host.guitar !== null
        sourceComponent: ToneMatchWindow {
            controller: host.guitar
            onInsertPanelRequested: (track, slot) => host.insertPanelRequested(track, slot)
        }
    }

    // --- Tone Match Drum (ADR-0325) ----------------------------------------------
    Loader {
        id: drumLoader
        objectName: "toneMatchDrumLoader"
        anchors.fill: parent
        z: 12
        active: host.drum !== null
        sourceComponent: ToneMatchDrumWindow {
            controller: host.drum
            onInsertPanelRequested: (track, slot) => host.insertPanelRequested(track, slot)
        }
    }
}
