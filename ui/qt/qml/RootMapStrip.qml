// SPDX-License-Identifier: GPL-3.0-or-later
//
// The row AS Root's panel carries over its controls (ADR-0413): the button that
// opens its note map and, beside it, whether there is one. Without a map the
// plug-in raises nothing, so this is the first thing its window says. No other
// plug-in shows it.
import QtQuick
import Sonora

Item {
    id: strip
    property var rootMap: null
    property InsertModel inserts: null
    signal mapRequested(int track, int slot)

    // Read again when the map is applied and when the panel's own values change
    // (an undo takes the map away).
    readonly property var told: {
        if (rootMap === null || inserts === null || !inserts.panelOpen) return ({ shown: false })
        const again = [rootMap.view, inserts.panelParams, inserts.panelSlotInfo]
        return again.length > 0 ? rootMap.panelState(inserts.panelTrack, inserts.panelSlot) : ({ shown: false })
    }
    visible: told.shown === true
    height: visible ? Math.max(open.height, words.implicitHeight) : 0

    SButton {
        id: open
        objectName: "rootMapOpen"
        width: 110
        implicitHeight: 26
        text: "Note Map..."
        tip: "The notes the boost follows: make them from the clean DI and correct them"
        active: strip.told.ready !== true
        onClicked: strip.mapRequested(strip.inserts.panelTrack, strip.inserts.panelSlot)
    }
    Text {
        id: words
        objectName: "rootMapState"
        anchors { left: open.right; leftMargin: Theme.space2; right: parent.right; verticalCenter: open.verticalCenter }
        wrapMode: Text.WordWrap
        text: strip.told.text !== undefined ? strip.told.text : ""
        color: strip.told.ready === true ? Theme.textSecondary : Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
