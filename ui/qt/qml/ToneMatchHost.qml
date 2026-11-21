// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the Tone Match windows live: the guitar window (ADR-0309).
// Split out of Main.qml. A window loads only when its controller is attached,
// and opens on a display track from the insert menu.
import QtQuick
import Sonora

Item {
    id: host
    property var guitar: null
    signal insertPanelRequested(int track, int slot)

    function showGuitar(track) { if (guitarLoader.item) guitarLoader.item.show(track) }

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
}
