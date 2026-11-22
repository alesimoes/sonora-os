// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analysis windows that sit over the shell (Tone Match, ADR-0309; Mix
// Balance, ADR-0315; Master Assistant, ADR-0318; Vocal Glue, ADR-0312/0313), each loaded only where its controller is wired. Kept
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
    signal insertPanelRequested(int track, int slot)

    function showToneMatch(track) { if (toneMatchLoader.item) toneMatchLoader.item.show(track) }
    function showMixBalance() { if (mixBalanceLoader.item) mixBalanceLoader.item.show() }
    function showMasterAssistant() { if (masterLoader.item) masterLoader.item.show() }
    function showVocalGlue(track) { if (vocalGlueLoader.item) vocalGlueLoader.item.show(track) }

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
}
