// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analysis windows that sit over the shell (Tone Match, ADR-0309; Mix
// Balance, ADR-0315; Master Assistant, ADR-0318; Vocal Glue, ADR-0312/0313; Guitar Rebuild, ADR-0379; AS Guitar Layer, ADR-0381; AS Root's note map, ADR-0413; Sync Tracks, ADR-0353), each loaded only where its controller is wired. Kept
// out of Main.qml, which is long enough: the shell asks to show one and
// hears when a window wants the insert panel opened.
import QtQuick
import Sonora

Item {
    id: ai
    property var toneMatch: null
    property var mixBalance: null
    property var masterAssistant: null
    property var vocalGlue: null
    property var guitarRebuild: null
    property var guitarLayer: null
    property var rootMap: null
    property var syncTracks: null
    property var drumKits: null
    signal insertPanelRequested(int track, int slot)

    function showToneMatch(track) { if (toneMatchLoader.item) toneMatchLoader.item.show(track) }
    function showMixBalance() { if (mixBalanceLoader.item) mixBalanceLoader.item.show() }
    function showMasterAssistant() { if (masterLoader.item) masterLoader.item.show() }
    function showVocalGlue(track) { if (vocalGlueLoader.item) vocalGlueLoader.item.show(track) }
    function showGuitarRebuild(strip) { if (guitarRebuildLoader.item) guitarRebuildLoader.item.show(strip) }
    function showGuitarLayer(strip) { if (guitarLayerLoader.item) guitarLayerLoader.item.show(strip) }
    function showRootMap(track, slot) { if (rootMapLoader.item) rootMapLoader.item.show(track, slot) }
    function showSyncTracks() { if (syncTracksLoader.item) syncTracksLoader.item.show() }
    // (-1, -1): not opened from a plug-in.
    function showDrumKits(track, slot) { if (drumKitLoader.item) drumKitLoader.item.show(track, slot) }

    Loader {
        id: toneMatchLoader
        objectName: "toneMatchLoader"
        anchors.fill: parent
        z: 12
        active: ai.toneMatch !== null
        sourceComponent: ToneMatchWindow {
            controller: ai.toneMatch
            onInsertPanelRequested: (track, slot) => ai.insertPanelRequested(track, slot)
        }
    }
    Loader {
        id: mixBalanceLoader
        objectName: "mixBalanceLoader"
        anchors.fill: parent
        z: 12
        active: ai.mixBalance !== null
        sourceComponent: MixBalanceWindow {
            controller: ai.mixBalance
            onInsertPanelRequested: (track, slot) => ai.insertPanelRequested(track, slot)
        }
    }
    Loader {
        id: masterLoader
        objectName: "masterAssistantLoader"
        anchors.fill: parent
        z: 12
        active: ai.masterAssistant !== null
        sourceComponent: MasterAssistantWindow {
            controller: ai.masterAssistant
            // One analysis window at a time: Mix Balance opens in its place.
            onMixBalanceRequested: { close(); ai.showMixBalance() }
            onInsertPanelRequested: (track, slot) => ai.insertPanelRequested(track, slot)
        }
    }
    Loader {
        id: vocalGlueLoader
        objectName: "vocalGlueLoader"
        anchors.fill: parent
        z: 12
        active: ai.vocalGlue !== null
        sourceComponent: VocalGlueWindow {
            controller: ai.vocalGlue
            onInsertPanelRequested: (track, slot) => ai.insertPanelRequested(track, slot)
        }
    }
    Loader {
        id: guitarRebuildLoader
        objectName: "guitarRebuildLoader"
        anchors.fill: parent
        z: 12
        active: ai.guitarRebuild !== null
        sourceComponent: GuitarRebuildWindow { controller: ai.guitarRebuild }
    }
    Loader {
        id: guitarLayerLoader
        objectName: "guitarLayerLoader"
        anchors.fill: parent
        z: 12
        active: ai.guitarLayer !== null
        sourceComponent: GuitarLayerWindow { controller: ai.guitarLayer }
    }
    Loader {
        id: rootMapLoader
        objectName: "rootMapLoader"
        anchors.fill: parent
        z: 12
        active: ai.rootMap !== null
        sourceComponent: RootMapWindow { controller: ai.rootMap }
    }
    Loader {
        id: syncTracksLoader
        objectName: "syncTracksLoader"
        anchors.fill: parent
        z: 12
        active: ai.syncTracks !== null
        sourceComponent: SyncTracksWindow { controller: ai.syncTracks }
    }
    Loader {
        id: drumKitLoader
        objectName: "drumKitLoader"
        anchors.fill: parent
        z: 12
        active: ai.drumKits !== null
        sourceComponent: DrumKitWindow { controller: ai.drumKits }
    }
    // The plug-in's "Make a kit..." button asks through the controller.
    Connections {
        target: ai.drumKits
        function onOpenRequested(track, slot) { ai.showDrumKits(track, slot) }
    }
    // The Mix Agent panel (ADR-0337) reads the `mixAgent` context property,
    // which exists only on an engine that announces agent.control; the Setup
    // menu opens it.
    Loader {
        id: agentLoader
        objectName: "agentLoader"
        anchors.fill: parent
        z: 12
        active: typeof mixAgent !== "undefined"
        sourceComponent: AgentWindow { controller: mixAgent }
    }
    Loader {
        objectName: "agentWaitingLoader"
        // Above the footer, between the Finisher's tips and the toasts.
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 48 }
        active: typeof mixAgent !== "undefined"
        sourceComponent: AgentWaitingPill { controller: mixAgent }
    }
}
